/*
 * look.c - reader and packer of look files; look.h has their format.
 *
 * Programs and lxa's own code count on the sizes of 3.1's fonts and images, so
 * they must be those (g_images, g_fonts).
 */
#include "look.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../rom/lxa_look.h"

#define MAX_FILE (1 << 20)      /* bytes; SaveLook's have 160 KB */
#define MAX_BOX 64              /* pixels of an image in either direction */
#define MAX_MENUS 255
#define MAX_COLUMNS 4096        /* of a font's strike */
#define SIZES 3                 /* med, low, hi: SYSISIZE_* */
#define LOOKS 3                 /* new, old, two colors: LXA_SYSI_LOOK flags, 0x10 each */
#define STATES 4
#define NOWHERE 0xffff          /* no place in the pool */
#define FIRST_HEIGHT 8          /* the heights that SaveLook saves the stretched rows for */
#define LAST_HEIGHT 20
#define MISSING 80              /* room for the name of a missing part */

static const char ROLES[] = "-BSDFKLT";
static const char *const g_states[STATES] = { "normal", "selected", "inactive", "disabled" };
static const char *const g_sizes[SIZES] = { "med", "low", "hi" };
static const char *const g_looks[LOOKS] = { "", "-old", "-two" };
static const struct { const char *name; int width, height; } g_shapes[LOOK_SHAPES] = {
    { "CYCLE", 11, 9 }, { "CHECK26X13", 26, 13 }
};
static const char *const g_pointers[LOOK_POINTERS] = { "DEFAULT", "BUSY" };

/* the images: SYSIA_Which and the sizes, which are the same in all looks */
static const struct
{
    const char *name;
    uint8_t which;
    bool stretches;             /* follows IA_Height, but in the old look: lxa_sysi_stretches() */
    bool menu;                  /* drawn in menus: has sizes for fonts, and no form for two colors */
    uint8_t width[SIZES], height[SIZES];
} g_images[] = {
    { "DEPTH",     0,  true,  false, { 24, 18, 24 }, { 11, 11, 11 } },
    { "ZOOM",      1,  true,  false, { 24, 18, 24 }, { 11, 11, 11 } },
    { "SIZE",      2,  false, false, { 18, 13, 18 }, { 10, 11, 10 } },
    { "CLOSE",     3,  true,  false, { 20, 15, 20 }, { 11, 11, 11 } },
    { "SDEPTH",    5,  true,  false, { 23, 17, 23 }, { 11, 11, 11 } },
    { "LEFT",      10, false, false, { 16, 16, 23 }, { 10, 11, 22 } },
    { "UP",        11, false, false, { 18, 13, 23 }, { 11, 11, 22 } },
    { "RIGHT",     12, false, false, { 16, 16, 23 }, { 10, 11, 22 } },
    { "DOWN",      13, false, false, { 18, 13, 23 }, { 11, 11, 22 } },
    { "CHECK",     14, false, false, { 26, 26, 26 }, { 11, 11, 11 } },
    { "MX",        15, false, false, { 17, 17, 17 }, { 9, 9, 9 } },
    { "MENUCHECK", 16, false, true,  { 15, 15, 15 }, { 8, 8, 8 } },
    { "AMIGAKEY",  17, false, true,  { 23, 23, 23 }, { 8, 8, 8 } },
};
#define IMAGES ((int)(sizeof(g_images) / sizeof(g_images[0])))

static const struct
{
    int xsize, ysize, baseline, style, flags, boldsmear, pri;
} g_fonts[LOOK_FONTS] = {
    { 8, 8, 6, 0, 65, 1, 10 },
    { 10, 9, 6, 8, 73, 1, 0 },
};

struct box
{
    int width, height, dx, dy, dw, dh;
};

struct image
{
    int line;                           /* where it began, 0: not there */
    struct box box;
    uint16_t state[STATES];             /* places in the pool */
    uint16_t rows;                      /* its list of stretched rows there */
};

struct menu
{
    int which;                          /* SYSIA_Which */
    struct box box;
    uint16_t bitmap;
};

struct font
{
    int line;
    int columns;                        /* of the strike */
    uint32_t loc[LOOK_GLYPHS];          /* 0: no such glyph yet (no glyph has no width) */
    char strike[9][MAX_COLUMNS];        /* '#', '.', 0: used by no glyph */
};

/* a look file while it is read, and what it had */
struct look
{
    char *next, *end;                   /* the rest of the text */
    int line;                           /* number of the line read last */
    uint32_t hash, hash_before;         /* with and without that line */
    char *err;
    size_t errlen;
    char missing[MISSING];              /* the first part that the file does not have */

    bool source;
    struct font font[LOOK_FONTS];
    struct image image[LOOKS * SIZES][IMAGES];
    struct menu menu[MAX_MENUS];
    int menus;
    /* the file's stretched rows by size (med, low) and image */
    struct { int line; bool given[MAX_BOX + 1]; uint8_t rows[MAX_BOX + 1][MAX_BOX]; } stretched[2][IMAGES];
    struct { int line, repeat; uint16_t bitmap; } shape[LOOK_SHAPES];
    struct { int line, x, y; uint16_t data[2 * (LOOK_POINTER_ROWS + 2)]; } pointer[LOOK_POINTERS];

    uint8_t pool[NOWHERE];              /* bitmaps and stretched rows, each only once */
    size_t pooled;
};

static bool fail_at(struct look *l, int line, const char *format, ...) __attribute__((format(printf, 3, 4)));

static bool fail_at(struct look *l, int line, const char *format, ...)
{
    char reason[200];
    va_list args;

    va_start(args, format);
    vsnprintf(reason, sizeof(reason), format, args);
    va_end(args);
    for (char *c = reason; *c; c++)     /* what the file has may be anything */
        if (*c < ' ' || *c == 0x7f)
            *c = '?';
    if (l->err && l->errlen)
        snprintf(l->err, l->errlen, "line %d: %s", line, reason);
    return false;
}

#define fail(l, ...) fail_at(l, (l)->line, __VA_ARGS__)

/* ------------------------------------------------------------------------ */
/* reading                                                                   */
/* ------------------------------------------------------------------------ */

static uint32_t fnv1a(uint32_t hash, const char *bytes, size_t n)
{
    while (n--)
        hash = (hash ^ (uint8_t)*bytes++) * 16777619u;
    return hash;
}

/* the next line without its end, or NULL behind the last one */
static char *next_line(struct look *l)
{
    char *line = l->next, *eol;

    if (line >= l->end)
        return NULL;
    eol = memchr(line, '\n', l->end - line);
    if (!eol)
        eol = l->end;                   /* there is room for the 0 */
    l->line++;
    l->hash_before = l->hash;
    l->hash = fnv1a(fnv1a(l->hash, line, eol - line), "\n", 1);
    *eol = 0;
    l->next = eol + 1;
    return line;
}

/* copies the text without the UTF-8 mark and the CRs of CR LF */
static bool copy_text(struct look *l, char *copy, const char *text, size_t len)
{
    int line = 1;
    size_t i = 0;

    l->next = l->end = copy;
    if (len >= 3 && !memcmp(text, "\xef\xbb\xbf", 3))
        i = 3;
    for (; i < len; i++)
    {
        if (text[i] == '\r' && i + 1 < len && text[i + 1] == '\n')
            continue;
        if (((uint8_t)text[i] < ' ' && text[i] != '\n' && text[i] != '\t') || (uint8_t)text[i] >= 0x7f)
            return fail_at(l, line, "this is no look file: it has a byte that is not ASCII text");
        if (text[i] == '\n')
            line++;
        *l->end++ = text[i];
    }
    *l->end = 0;
    return true;
}

/* the index of word in list, or -1 */
static int find(const char *word, const char *const *list, int n)
{
    int i;

    for (i = 0; i < n; i++)
        if (!strcmp(word, list[i]))
            return i;
    return -1;
}

static int find_image(const char *name)
{
    int i;

    for (i = 0; i < IMAGES; i++)
        if (!strcmp(name, g_images[i].name))
            return i;
    return -1;
}

/* reads height rows of width of the characters in allowed into cells */
static bool read_rows(struct look *l, char *cells, int width, int height, const char *allowed)
{
    int y;

    for (y = 0; y < height; y++)
    {
        const char *row = next_line(l);
        size_t ok;

        if (!row)
            return fail(l, "the file ends here, in the middle of a picture");
        ok = strspn(row, allowed);
        if (row[ok])
            return fail(l, "row %d of the picture has a '%c': only %s are allowed", y + 1, row[ok], allowed);
        if (ok != (size_t)width)
            return fail(l, "row %d of the picture has %zu characters instead of %d", y + 1, ok, width);
        memcpy(cells + y * width, row, width);
    }
    return true;
}

/* the picture of a glyph or shape: a row too many would be taken for a comment */
static bool read_dots(struct look *l, char *cells, int width, int height)
{
    if (!read_rows(l, cells, width, height, "#."))
        return false;
    if (l->next < l->end && strspn(l->next, "#.") == (size_t)width && (!l->next[width] || l->next[width] == '\n'))
        return fail_at(l, l->line + 1, "the picture has more than %d rows", height);
    return true;
}

/* finds n bytes in the pool or puts them there */
static bool pool_add(struct look *l, const uint8_t *bytes, size_t n, uint16_t *place)
{
    size_t i;

    for (i = 0; i + n <= l->pooled; i++)
        if (l->pool[i] == bytes[0] && !memcmp(l->pool + i, bytes, n))
        {
            *place = i;
            return true;
        }
    if (n > sizeof(l->pool) - l->pooled)
        return fail(l, "the pictures are too large together");
    memcpy(l->pool + l->pooled, bytes, n);
    *place = l->pooled;
    l->pooled += n;
    return true;
}

/* packs the roles of a picture by runs */
static bool pool_picture(struct look *l, const char *cells, int n, uint16_t *place)
{
    uint8_t packed[MAX_BOX * MAX_BOX];
    size_t used = 0;
    int i, run;

    for (i = 0; i < n; i += run)
    {
        for (run = 1; i + run < n && run < 31 && cells[i + run] == cells[i]; run++)
            ;
        packed[used++] = run << 3 | (strchr(ROLES, cells[i]) - ROLES);
    }
    return pool_add(l, packed, used, place);
}

static bool read_picture(struct look *l, const struct box *b, uint16_t *place)
{
    char cells[MAX_BOX * MAX_BOX];

    return read_rows(l, cells, b->dw, b->dh, ROLES) && pool_picture(l, cells, b->dw * b->dh, place);
}

/* A box may stand out of its image by one pixel, as the line beside 3.1's
 * depth gadget does. */
static bool check_box(struct look *l, const struct box *b)
{
    if (b->dw < 1 || b->dh < 1 || b->dw > MAX_BOX || b->dh > MAX_BOX)
        return fail(l, "a box of %dx%d: it must have 1x1 to %dx%d pixels", b->dw, b->dh, MAX_BOX, MAX_BOX);
    if (b->dx < -1 || b->dy < -1 || b->dx + b->dw > b->width + 1 || b->dy + b->dh > b->height + 1)
        return fail(l, "the box stands out of the image by more than a pixel");
    return true;
}

/* Is the image i in size and look k stretched?  Those in the old look are not. */
static bool stretches(int k, int i)
{
    return g_images[i].stretches && k / SIZES != 1;
}

static bool read_image(struct look *l, const char *line)
{
    char name[16], size[16], state[16], same[16] = "";
    struct box b;
    struct image *im;
    int i, s, k, st, n = 0;

    sscanf(line, "image %15s %15s %15s %4dx%4d at %4d,%4d box %4dx%4d%n same %15s%n", name, size, state,
           &b.width, &b.height, &b.dx, &b.dy, &b.dw, &b.dh, &n, same, &n);
    if (!n || line[n])
        return fail(l, "not understood: image <NAME> <size> <state> <w>x<h> at <x>,<y> box <w>x<h> [same <state>]");
    if ((i = find_image(name)) < 0)
        return fail(l, "there is no image %s", name);
    for (k = LOOKS * SIZES - 1; k >= 0; k--)
    {
        char known[16];

        snprintf(known, sizeof(known), "%s%s", g_sizes[k % SIZES], g_looks[k / SIZES]);
        if (!strcmp(size, known))
            break;
    }
    if (k < 0)
        return fail(l, "there is no size %s: med, low or hi, and -old or -two behind it", size);
    if ((st = find(state, g_states, STATES)) < 0)
        return fail(l, "there is no state %s", state);
    if (b.width != g_images[i].width[k % SIZES] || b.height != g_images[i].height[k % SIZES])
        return fail(l, "%s %s must have %dx%d pixels", name, size, g_images[i].width[k % SIZES],
                    g_images[i].height[k % SIZES]);
    if (!check_box(l, &b))
        return false;
    if (stretches(k, i) && (b.dy || b.dh != b.height))
        return fail(l, "the box of %s %s must be as high as the image, which is stretched", name, size);
    im = &l->image[k][i];
    if (!im->line)
    {
        im->line = l->line;
        im->box = b;
        for (s = 0; s < STATES; s++)
            im->state[s] = NOWHERE;
    }
    if (memcmp(&im->box, &b, sizeof(b)))
        return fail(l, "all states of an image must have the same place and box");
    if (im->state[st] != NOWHERE)
        return fail(l, "%s %s %s is there twice", name, size, state);
    if (!*same)
        return read_picture(l, &b, &im->state[st]);
    if ((s = find(same, g_states, STATES)) < 0)
        return fail(l, "there is no state %s", same);
    if (im->state[s] == NOWHERE)
        return fail(l, "%s %s %s must come before this line", name, size, same);
    im->state[st] = im->state[s];
    return true;
}

static struct menu *find_menu(struct look *l, int which, int width, int height)
{
    int i;

    for (i = 0; i < l->menus; i++)
        if (l->menu[i].which == which && l->menu[i].box.width == width && l->menu[i].box.height == height)
            return &l->menu[i];
    return NULL;
}

static bool read_menu(struct look *l, const char *line)
{
    char name[16];
    struct box b;
    struct menu *m;
    int i, n = 0;

    sscanf(line, "menu %15s %4dx%4d at %4d,%4d box %4dx%4d%n", name, &b.width, &b.height, &b.dx, &b.dy, &b.dw,
           &b.dh, &n);
    if (!n || line[n])
        return fail(l, "not understood: menu <NAME> <w>x<h> at <x>,<y> box <w>x<h>");
    if ((i = find_image(name)) < 0 || !g_images[i].menu)
        return fail(l, "there is no menu image %s", name);
    if (b.width < 1 || b.height < 1 || b.width > MAX_BOX || b.height > MAX_BOX)
        return fail(l, "an image of %dx%d: it must have 1x1 to %dx%d pixels", b.width, b.height, MAX_BOX, MAX_BOX);
    if (!check_box(l, &b))
        return false;
    if (find_menu(l, g_images[i].which, b.width, b.height))
        return fail(l, "%s %dx%d is there twice", name, b.width, b.height);
    if (l->menus == MAX_MENUS)
        return fail(l, "more than %d menu images", MAX_MENUS);
    m = &l->menu[l->menus++];
    m->which = g_images[i].which;
    m->box = b;
    return read_picture(l, &b, &m->bitmap);
}

static bool read_stretched(struct look *l, const char *line)
{
    char name[16], size[16];
    int i, s, height, y, row, n = 0;

    sscanf(line, "rows %15s %15s %4d :%n", name, size, &height, &n);
    if (!n)
        return fail(l, "not understood: rows <NAME> <med|low> <height>: <n> <n> ...");
    if ((i = find_image(name)) < 0 || !g_images[i].stretches)
        return fail(l, "there is no image %s that is stretched", name);
    if ((s = find(size, g_sizes, 2)) < 0)       /* hi uses those of med */
        return fail(l, "there is no size %s: med or low", size);
    if (height < 3 || height > MAX_BOX)
        return fail(l, "height %d: it must be 3 to %d", height, MAX_BOX);
    if (l->stretched[s][i].given[height])
        return fail(l, "%s %s %d is there twice", name, size, height);
    for (y = 0; y < height; y++)
    {
        line += n;
        n = 0;
        if (sscanf(line, "%4d%n", &row, &n) != 1)
            return fail(l, "%d rows instead of %d", y, height);
        if (line[n] && line[n] != ' ' && line[n] != '\t')
            return fail(l, "not understood: number %d of the rows", y + 1);
        if (row < 0 || row >= g_images[i].height[s])
            return fail(l, "row %d: the image has rows 0 to %d", row, g_images[i].height[s] - 1);
        l->stretched[s][i].rows[height][y] = row;
    }
    if (line[n + strspn(line + n, " \t")])
        return fail(l, "more than %d rows", height);
    l->stretched[s][i].given[height] = true;
    l->stretched[s][i].line = l->line;
    return true;
}

/* Gives every image of the file its list of stretched rows: those of med for
 * hi, too, and the same with two colors. */
static bool list_rows(struct look *l)
{
    int i, k, s, height;

    for (s = 0; s < 2; s++)
        for (i = 0; i < IMAGES; i++)
        {
            uint8_t list[(MAX_BOX + 1) * (MAX_BOX + 1)];
            size_t used = 0;
            bool wanted = false;

            for (height = 0; height <= MAX_BOX; height++)
                if (l->stretched[s][i].given[height])
                {
                    list[used++] = height;
                    memcpy(list + used, l->stretched[s][i].rows[height], height);
                    used += height;
                }
            list[used++] = 0;
            for (k = 0; k < LOOKS * SIZES; k++)
            {
                struct image *im = &l->image[k][i];

                if (!im->line || (k % SIZES == 1) != s)
                    continue;
                if (!pool_add(l, stretches(k, i) ? list : (const uint8_t *)"", stretches(k, i) ? used : 1, &im->rows))
                    return false;
                wanted |= stretches(k, i);
            }
            if (l->stretched[s][i].line && !wanted)
                return fail_at(l, l->stretched[s][i].line, "rows of %s %s, but the file has no such image",
                               g_images[i].name, g_sizes[s]);
        }
    return true;
}

static bool read_shape(struct look *l, const char *line)
{
    char name[16], cells[MAX_BOX * MAX_BOX];
    int i, k, w, h, repeat = -1, n = 0;

    sscanf(line, "shape %15s %4dx%4d%n repeat %4d%n", name, &w, &h, &n, &repeat, &n);
    if (!n || line[n])
        return fail(l, "not understood: shape <NAME> <w>x<h> [repeat <row>]");
    for (i = LOOK_SHAPES - 1; i >= 0 && strcmp(name, g_shapes[i].name); i--)
        ;
    if (i < 0)
        return fail(l, "there is no shape %s", name);
    if (l->shape[i].line)
        return fail(l, "shape %s is there twice", name);
    if (w != g_shapes[i].width || h != g_shapes[i].height)
        return fail(l, "shape %s must have %dx%d pixels", name, g_shapes[i].width, g_shapes[i].height);
    if (i == LOOK_CYCLE ? repeat < 0 || repeat >= h : repeat != -1)
        return fail(l, i == LOOK_CYCLE ? "shape CYCLE needs repeat, 0 to 8" : "shape %s has no repeat", name);
    l->shape[i].line = l->line;
    l->shape[i].repeat = repeat < 0 ? 0 : repeat;
    if (!read_dots(l, cells, w, h))
        return false;
    for (k = 0; k < w * h; k++)
        cells[k] = cells[k] == '#' ? 'T' : '-';
    return pool_picture(l, cells, w * h, &l->shape[i].bitmap);
}

static bool read_pointer(struct look *l, const char *line)
{
    char name[16], cells[LOOK_POINTER_ROWS * 16];
    int i, k, h, x, y, n = 0;

    sscanf(line, "pointer %15s %4d offset %4d,%4d%n", name, &h, &x, &y, &n);
    if (!n || line[n])
        return fail(l, "not understood: pointer <NAME> <h> offset <x>,<y>");
    if ((i = find(name, g_pointers, LOOK_POINTERS)) < 0)
        return fail(l, "there is no pointer %s", name);
    if (l->pointer[i].line)
        return fail(l, "pointer %s is there twice", name);
    if (h != LOOK_POINTER_ROWS)
        return fail(l, "a pointer must have %d rows", LOOK_POINTER_ROWS);
    if (x < -16 || x > 0 || y < -16 || y > 0)
        return fail(l, "offset %d,%d: both must be -16 to 0", x, y);
    l->pointer[i].line = l->line;
    l->pointer[i].x = x;
    l->pointer[i].y = y;
    if (!read_rows(l, cells, 16, h, "0123"))
        return false;
    for (k = 0; k < h * 16; k++)
    {
        uint16_t *words = &l->pointer[i].data[2 + 2 * (k / 16)];
        int color = cells[k] - '0';

        words[0] = words[0] << 1 | (color & 1);
        words[1] = words[1] << 1 | color >> 1;
    }
    return true;
}

/* how many columns the strike may have.  Topaz 8 has the same room in every look
 * (put_look()): enough for glyphs that are all different. */
static int max_columns(const struct look *l, const struct font *f)
{
    return f == &l->font[LOOK_TOPAZ8] ? (LOOK_GLYPHS + 1) * 8 : MAX_COLUMNS;
}

/* the column of an earlier glyph that looks like cells, or the first one
 * behind all glyphs */
static int glyph_place(const struct font *f, const char *cells, int width, int height)
{
    int g, y;

    for (g = 0; g < LOOK_GLYPHS; g++)
    {
        int x = f->loc[g] >> 16;

        if ((f->loc[g] & 0xffff) != (uint32_t)width)
            continue;
        for (y = 0; y < height && !memcmp(f->strike[y] + x, cells + y * width, width); y++)
            ;
        if (y == height)
            return x;
    }
    return f->columns;
}

static bool read_glyph(struct look *l, struct font *f, const char *line)
{
    char code[16], cells[16 * 16];
    int xsize = g_fonts[f - l->font].xsize, ysize = g_fonts[f - l->font].ysize;
    int g = -1, place = -1, width = 0, x, y, m = 0, n = 0;
    bool has_loc;

    sscanf(line, "glyph %15s%n loc %5d %4d%n", code, &m, &place, &width, &n);
    has_loc = m && line[m];
    if (!m || (has_loc && (!n || line[n])))
        return fail(l, "not understood: glyph <code|default> [loc <offset> <width>]");
    if (!strcmp(code, "default"))
        g = LOOK_GLYPHS - 1;
    else if (sscanf(code, "%4d%n", &g, &n) == 1 && !code[n] && g >= LOOK_LOCHAR && g <= LOOK_HICHAR)
        g -= LOOK_LOCHAR;
    else
        return fail(l, "there is no glyph %s: %d to %d or default", code, LOOK_LOCHAR, LOOK_HICHAR);
    if (f->loc[g])
        return fail(l, "glyph %s is there twice", code);
    if (!has_loc)
        width = xsize;
    else if (width < 1 || width > xsize || place < 0 || place + width > max_columns(l, f))
        return fail(l, "loc %d %d: the width must be 1 to %d, the end at most %d", place, width, xsize, max_columns(l, f));
    if (!read_dots(l, cells, width, ysize))
        return false;
    if (!has_loc)
        place = glyph_place(f, cells, width, ysize);
    if (place + width > max_columns(l, f))
        return fail(l, "the glyphs are too wide together");
    for (y = 0; y < ysize; y++)
        for (x = 0; x < width; x++)
        {
            char *pixel = &f->strike[y][place + x];

            if (*pixel && *pixel != cells[y * width + x])
                return fail(l, "glyph %s overlaps with another one that has other pixels there", code);
            *pixel = cells[y * width + x];
        }
    f->loc[g] = (uint32_t)place << 16 | width;
    if (place + width > f->columns)
        f->columns = place + width;
    return true;
}

/* returns the font, whose glyphs follow, or NULL */
static struct font *read_font(struct look *l, const char *line)
{
    int number, xsize, ysize, baseline, unused[4], n = 0;
    struct font *f;

    sscanf(line, "font %4d %4dx%4d baseline %4d style %4d flags %4d boldsmear %4d pri %4d%n", &number, &xsize, &ysize,
           &baseline, &unused[0], &unused[1], &unused[2], &unused[3], &n);
    if (!n || line[n])
    {
        fail(l, "not understood: font <8|9> <x>x<y> baseline <n> style <n> flags <n> boldsmear <n> pri <n>");
        return NULL;
    }
    if (number != 8 && number != 9)
    {
        fail(l, "there is no font %d: 8 or 9", number);
        return NULL;
    }
    f = &l->font[number - 8];
    if (f->line)
    {
        fail(l, "font %d is there twice", number);
        return NULL;
    }
    if (xsize != g_fonts[number - 8].xsize || ysize != g_fonts[number - 8].ysize
        || baseline != g_fonts[number - 8].baseline)
    {
        fail(l, "it must be as on 3.1: font %d %dx%d baseline %d", number, g_fonts[number - 8].xsize,
             g_fonts[number - 8].ysize, g_fonts[number - 8].baseline);
        return NULL;
    }
    f->line = l->line;
    return f;
}

static bool read_end(struct look *l, const char *line)
{
    if (strcmp(line, "end"))
    {
        if (strncmp(line, "end ", 4) || strspn(line + 4, "0123456789abcdefABCDEF") != 8 || line[12])
            return fail(l, "not understood: end [<8 hex digits>]");
        if (strtoul(line + 4, NULL, 16) != l->hash_before)
            return fail(l, "the file was changed or damaged: its hash is %08x", (unsigned)l->hash_before);
    }
    while ((line = next_line(l)))
        if (*line)
            return fail(l, "text behind the end");
    return true;
}

static bool read_look(struct look *l)
{
    const char *line = next_line(l);
    struct font *font = NULL;
    char word[16];

    if (!line || strcmp(line, "LXA-LOOK 1"))
    {
        l->line = 1;
        return fail(l, line && !strncmp(line, "LXA-LOOK ", 9) ? "a look file of a version that this lxa cannot read"
                                                              : "this is no look file: it does not begin with LXA-LOOK 1");
    }
    while ((line = next_line(l)))
    {
        bool ok;

        if (!*line || *line == '#')
            continue;
        if (sscanf(line, "%15s", word) != 1)
            continue;                   /* only blanks */
        if (!strcmp(word, "glyph"))
        {
            if (!font)
                return fail(l, "a glyph must follow a font");
            if (!read_glyph(l, font, line))
                return false;
            continue;
        }
        font = NULL;
        if (!strcmp(word, "end"))
            return read_end(l, line);
        if (!strcmp(word, "source"))
        {
            if (l->source)
                return fail(l, "source is there twice");
            ok = l->source = true;
        }
        else if (!strcmp(word, "font"))
            ok = (font = read_font(l, line)) != NULL;
        else if (!strcmp(word, "image"))
            ok = read_image(l, line);
        else if (!strcmp(word, "menu"))
            ok = read_menu(l, line);
        else if (!strcmp(word, "rows"))
            ok = read_stretched(l, line);
        else if (!strcmp(word, "shape"))
            ok = read_shape(l, line);
        else if (!strcmp(word, "pointer"))
            ok = read_pointer(l, line);
        else
            return fail(l, "not understood: %s", word);
        if (!ok)
            return false;
    }
    return fail(l, "the file is cut off: its last line must be \"end\"");
}

/* what is there must be whole */
static bool check_whole(struct look *l)
{
    int i, k, n;

    for (i = 0; i < LOOK_FONTS; i++)
        for (n = 0; l->font[i].line && n < LOOK_GLYPHS; n++)
            if (!l->font[i].loc[n])
                return n == LOOK_GLYPHS - 1
                    ? fail_at(l, l->font[i].line, "font %d has no glyph default", 8 + i)
                    : fail_at(l, l->font[i].line, "font %d has no glyph %d", 8 + i, LOOK_LOCHAR + n);
    for (k = 0; k < LOOKS * SIZES; k++)
        for (i = 0; i < IMAGES; i++)
            for (n = 0; l->image[k][i].line && n < STATES; n++)
                if (l->image[k][i].state[n] == NOWHERE)
                    return fail_at(l, l->image[k][i].line, "image %s %s%s has no state %s", g_images[i].name,
                                   g_sizes[k % SIZES], g_looks[k / SIZES], g_states[n]);
    return true;
}

/* ------------------------------------------------------------------------ */
/* what the file leaves out                                                  */
/* ------------------------------------------------------------------------ */

static unsigned get16(const uint8_t *p)
{
    return p[0] << 8 | p[1];
}

#define GET16(s, type, field) get16((s) + offsetof(type, field))
#define GET8(s, type, field) ((s)[offsetof(type, field)])
#define GETS8(s, type, field) ((int8_t)(s)[offsetof(type, field)])

static bool is_area(const uint8_t *p, size_t room)
{
    return room >= sizeof(struct Look) && !memcmp(p, LXA_LOOK_MARK, LXA_LOOK_MARK_SIZE)
        && GET16(p, struct Look, size) <= room && GET16(p, struct Look, size) >= GET16(p, struct Look, used)
        && GET16(p, struct Look, used) >= sizeof(struct Look);
}

/* base, and where it ends */
struct base
{
    const uint8_t *area;
    size_t used;
};

static bool damaged(struct look *l)
{
    return fail(l, "lxa's own look, which has what this file leaves out, is damaged");
}

/* n bytes at place, NULL if base does not have them */
static const uint8_t *inside(const struct base *b, size_t place, size_t n)
{
    return place <= b->used && n <= b->used - place ? b->area + place : NULL;
}

/* base's packed bitmap of n pixels at place */
static bool take_picture(struct look *l, const struct base *b, unsigned place, int n, uint16_t *to)
{
    size_t bytes = 0;

    while (n > 0)
    {
        const uint8_t *run = inside(b, place + bytes, 1);

        if (!run || !(*run >> 3))
            return damaged(l);
        n -= *run >> 3;
        bytes++;
    }
    return n < 0 ? damaged(l) : pool_add(l, b->area + place, bytes, to);
}

/* base's list of stretched rows at place, of an image of height rows */
static bool take_rows(struct look *l, const struct base *b, unsigned place, int height, uint16_t *to)
{
    const uint8_t *p;
    size_t bytes = 0;
    int y;

    while ((p = inside(b, place + bytes, 1)) && *p)
    {
        if (*p > MAX_BOX || !inside(b, place + bytes, 1 + *p))
            return damaged(l);
        for (y = 1; y <= *p; y++)
            if (p[y] >= height)
                return damaged(l);
        bytes += 1 + *p;
    }
    return p ? pool_add(l, b->area + place, bytes + 1, to) : damaged(l);
}

static bool take_font(struct look *l, const struct base *b, int n)
{
    struct font *f = &l->font[n];
    const uint8_t *from = b->area + offsetof(struct Look, font[n]);
    int modulo = GET16(from, struct LookFont, modulo), ysize = g_fonts[n].ysize, i, x, y;
    const uint8_t *loc = inside(b, GET16(from, struct LookFont, loc), 4 * LOOK_GLYPHS);
    const uint8_t *data = inside(b, GET16(from, struct LookFont, data), modulo * ysize);

    if (!loc || !data || modulo * 8 > max_columns(l, f))
        return damaged(l);
    f->line = 1;
    f->columns = modulo * 8;
    for (i = 0; i < LOOK_GLYPHS; i++)
    {
        unsigned place = get16(loc + 4 * i), width = get16(loc + 4 * i + 2);

        if (width < 1 || width > (unsigned)g_fonts[n].xsize || place + width > (unsigned)f->columns)
            return damaged(l);
        f->loc[i] = (uint32_t)place << 16 | width;
    }
    for (y = 0; y < ysize; y++)
        for (x = 0; x < f->columns; x++)
            f->strike[y][x] = data[y * modulo + x / 8] >> (7 - x % 8) & 1 ? '#' : '.';
    return true;
}

static struct box take_box(const uint8_t *from, size_t width, size_t dx, size_t dw)
{
    return (struct box){ from[width], from[width + 1], (int8_t)from[dx], (int8_t)from[dx + 1], from[dw], from[dw + 1] };
}

/* the index of the image, or -1 */
static int image_of(int which)
{
    int i;

    for (i = IMAGES - 1; i >= 0 && g_images[i].which != which; i--)
        ;
    return i;
}

static bool take_image(struct look *l, const struct base *b, const uint8_t *p)
{
    int size = GET8(p, struct LookImage, size), i = image_of(GET8(p, struct LookImage, which)), k, s;
    struct image *im;

    if (i < 0 || size >> 4 >= LOOKS || (size & 15) >= SIZES)
        return damaged(l);
    k = (size >> 4) * SIZES + (size & 15);
    im = &l->image[k][i];
    if (im->line)
        return true;
    im->line = 1;
    im->box = take_box(p, offsetof(struct LookImage, width), offsetof(struct LookImage, dx),
                       offsetof(struct LookImage, dw));
    if (im->box.width != g_images[i].width[k % SIZES] || im->box.height != g_images[i].height[k % SIZES]
        || !check_box(l, &im->box) || (stretches(k, i) && (im->box.dy || im->box.dh != im->box.height)))
        return damaged(l);
    for (s = 0; s < STATES; s++)
        if (!take_picture(l, b, GET16(p, struct LookImage, state[s]), im->box.dw * im->box.dh, &im->state[s]))
            return false;
    return take_rows(l, b, GET16(p, struct LookImage, rows), im->box.height, &im->rows);
}

static bool take_menu(struct look *l, const struct base *b, const uint8_t *p)
{
    struct menu m = { .which = GET8(p, struct LookMenu, which) };
    int i = image_of(m.which);

    m.box = take_box(p, offsetof(struct LookMenu, width), offsetof(struct LookMenu, dx),
                     offsetof(struct LookMenu, dw));
    if (i < 0 || !g_images[i].menu || !check_box(l, &m.box))
        return damaged(l);
    if (find_menu(l, m.which, m.box.width, m.box.height))
        return true;
    if (l->menus == MAX_MENUS)
        return fail(l, "more than %d menu images, with those of lxa's own look", MAX_MENUS);
    if (!l->missing[0])
        snprintf(l->missing, sizeof(l->missing), "menu %s %dx%d is missing", g_images[i].name, m.box.width, m.box.height);
    if (!take_picture(l, b, GET16(p, struct LookMenu, bitmap), m.box.dw * m.box.dh, &m.bitmap))
        return false;
    l->menu[l->menus++] = m;
    return true;
}

static bool take_shape(struct look *l, const struct base *b, int n)
{
    const uint8_t *p = b->area + offsetof(struct Look, shape[n]);
    int width = GET8(p, struct LookShape, width), height = GET8(p, struct LookShape, height);

    if (width != g_shapes[n].width || height != g_shapes[n].height || GET8(p, struct LookShape, repeat) >= height)
        return damaged(l);
    l->shape[n].line = 1;
    l->shape[n].repeat = GET8(p, struct LookShape, repeat);
    return take_picture(l, b, GET16(p, struct LookShape, bitmap), width * height, &l->shape[n].bitmap);
}

/* takes what the file does not have from the area of size bytes */
static bool take_missing(struct look *l, const uint8_t *area, size_t size)
{
    struct base b = { area, 0 };
    const uint8_t *p;
    int i, k, n;

    if (!is_area(area, size))
        return damaged(l);
    b.used = GET16(area, struct Look, used);
    for (i = 0; i < LOOK_FONTS; i++)
        if (!l->font[i].line && !take_font(l, &b, i))
            return false;
    n = GET16(area, struct Look, image_count);
    p = inside(&b, GET16(area, struct Look, images), n * sizeof(struct LookImage));
    if (!p)
        return damaged(l);
    for (; n > 0; n--, p += sizeof(struct LookImage))
        if (!take_image(l, &b, p))
            return false;
    n = GET16(area, struct Look, menu_count);
    p = inside(&b, GET16(area, struct Look, menus), n * sizeof(struct LookMenu));
    if (!p)
        return damaged(l);
    for (; n > 0; n--, p += sizeof(struct LookMenu))
        if (!take_menu(l, &b, p))
            return false;
    for (i = 0; i < LOOK_SHAPES; i++)
        if (!l->shape[i].line && !take_shape(l, &b, i))
            return false;
    for (i = 0; i < LOOK_POINTERS; i++)
    {
        p = area + offsetof(struct Look, pointer[i]);
        if (l->pointer[i].line)
            continue;
        l->pointer[i].line = 1;
        l->pointer[i].x = GETS8(p, struct LookPointer, xoffset);
        l->pointer[i].y = GETS8(p, struct LookPointer, yoffset);
        for (k = 0; k < 2 * (LOOK_POINTER_ROWS + 2); k++)
            l->pointer[i].data[k] = GET16(p, struct LookPointer, data[k]);
    }
    return true;
}

/* Whether a part is not there that the ROM needs; missing says which.  Rows are none:
 * an image without them is stretched evenly. */
static bool lacks_part(const struct look *l, char *missing, size_t size)
{
    int i, k, n;

    for (i = 0; i < LOOK_FONTS; i++)
        if (!l->font[i].line)
            return snprintf(missing, size, "font %d is missing", 8 + i) > 0;
    for (k = 0; k < LOOKS * SIZES; k++)
        for (i = 0; i < IMAGES; i++)
            if (!l->image[k][i].line && !(g_images[i].menu && k / SIZES == 2))
                return snprintf(missing, size, "image %s %s%s is missing", g_images[i].name, g_sizes[k % SIZES], g_looks[k / SIZES]) > 0;
    for (i = 0; i < IMAGES; i++)
    {
        for (n = 0; n < l->menus && l->menu[n].which != g_images[i].which; n++)
            ;
        if (g_images[i].menu && n == l->menus)
            return snprintf(missing, size, "menu %s is missing", g_images[i].name) > 0;
    }
    for (i = 0; i < LOOK_SHAPES; i++)
        if (!l->shape[i].line)
            return snprintf(missing, size, "shape %s is missing", g_shapes[i].name) > 0;
    for (i = 0; i < LOOK_POINTERS; i++)
        if (!l->pointer[i].line)
            return snprintf(missing, size, "pointer %s is missing", g_pointers[i]) > 0;
    return false;
}

/* Everything must be there now, from the file or the base. */
static bool check_complete(struct look *l)
{
    char missing[MISSING];

    return !lacks_part(l, missing, sizeof(missing)) || fail(l, "%s", missing);
}

/* what the file does not have; the menu images of other sizes finds take_menu() */
static void find_missing(struct look *l)
{
    int i, s, height;

    if (lacks_part(l, l->missing, sizeof(l->missing)))
        return;
    for (i = 0; i < IMAGES; i++)
        for (s = 0; s < 2; s++)
            for (height = FIRST_HEIGHT; g_images[i].stretches && height <= LAST_HEIGHT; height++)
                if (height != g_images[i].height[s] && !l->stretched[s][i].given[height])
                {
                    snprintf(l->missing, sizeof(l->missing), "rows %s %s %d is missing", g_images[i].name, g_sizes[s], height);
                    return;
                }
}

/* ------------------------------------------------------------------------ */
/* the area                                                                  */
/* ------------------------------------------------------------------------ */

static void put16(uint8_t *p, unsigned v)
{
    p[0] = v >> 8;
    p[1] = v;
}

#define PUT16(s, type, field, v) put16((s) + offsetof(type, field), v)
#define PUT8(s, type, field, v) ((s)[offsetof(type, field)] = (v))

static void put_box(uint8_t *to, size_t width, size_t dx, size_t dw, const struct box *b)
{
    to[width] = b->width;
    to[width + 1] = b->height;
    to[dx] = b->dx;
    to[dx + 1] = b->dy;
    to[dw] = b->dw;
    to[dw + 1] = b->dh;
}

static int modulo_of(const struct font *f)
{
    return (f->columns + 15) / 16 * 2;
}

static void put_font(const struct look *l, int n, uint8_t *area, size_t loc, size_t data)
{
    const struct font *f = &l->font[n];
    uint8_t *to = area + offsetof(struct Look, font[n]);
    int modulo = modulo_of(f), i, x, y;

    PUT8(to, struct LookFont, ysize, g_fonts[n].ysize);
    PUT8(to, struct LookFont, xsize, g_fonts[n].xsize);
    PUT8(to, struct LookFont, baseline, g_fonts[n].baseline);
    PUT8(to, struct LookFont, style, g_fonts[n].style);
    PUT8(to, struct LookFont, flags, g_fonts[n].flags);
    PUT8(to, struct LookFont, boldsmear, g_fonts[n].boldsmear);
    PUT8(to, struct LookFont, pri, g_fonts[n].pri);
    PUT16(to, struct LookFont, modulo, modulo);
    PUT16(to, struct LookFont, loc, loc);
    PUT16(to, struct LookFont, data, data);
    for (i = 0; i < LOOK_GLYPHS; i++)
    {
        put16(area + loc + 4 * i, f->loc[i] >> 16);
        put16(area + loc + 4 * i + 2, f->loc[i] & 0xffff);
    }
    for (y = 0; y < g_fonts[n].ysize; y++)
        for (x = 0; x < f->columns; x++)
            if (f->strike[y][x] == '#')
                area[data + y * modulo + x / 8] |= 0x80 >> x % 8;
}

/* writes everything into area, whose size bytes are 0 */
static bool put_look(struct look *l, uint8_t *area, size_t size)
{
    size_t loc = (sizeof(struct Look) + 3) & ~(size_t)3, images, menus, pool, data[LOOK_FONTS];
    int i, k, s, image_count = 0;
    uint8_t *p;

    for (k = 0; k < LOOKS * SIZES; k++)
        for (i = 0; i < IMAGES; i++)
            image_count += l->image[k][i].line != 0;

    /* The fonts first and at the same place in every look: programs see these
     * addresses. */
    data[LOOK_TOPAZ8] = loc + LOOK_FONTS * 4 * LOOK_GLYPHS;
    data[LOOK_TOPAZ9] = data[LOOK_TOPAZ8] + max_columns(l, &l->font[LOOK_TOPAZ8]) / 8 * g_fonts[LOOK_TOPAZ8].ysize;
    images = data[LOOK_TOPAZ9] + modulo_of(&l->font[LOOK_TOPAZ9]) * g_fonts[LOOK_TOPAZ9].ysize;
    menus = images + image_count * sizeof(struct LookImage);
    pool = menus + l->menus * sizeof(struct LookMenu);
    if (pool + l->pooled > size || size > 0xffff)
        return fail(l, "the look is too large: it needs %zu bytes, there are %zu", pool + l->pooled, size);

    memcpy(area, LXA_LOOK_MARK, LXA_LOOK_MARK_SIZE);
    PUT16(area, struct Look, size, size);
    PUT16(area, struct Look, used, pool + l->pooled);
    PUT16(area, struct Look, image_count, image_count);
    PUT16(area, struct Look, images, images);
    PUT16(area, struct Look, menu_count, l->menus);
    PUT16(area, struct Look, menus, menus);
    for (i = 0; i < LOOK_FONTS; i++)
        put_font(l, i, area, loc + i * 4 * LOOK_GLYPHS, data[i]);
    for (i = 0; i < LOOK_SHAPES; i++)
    {
        p = area + offsetof(struct Look, shape[i]);
        PUT8(p, struct LookShape, width, g_shapes[i].width);
        PUT8(p, struct LookShape, height, g_shapes[i].height);
        PUT8(p, struct LookShape, repeat, l->shape[i].repeat);
        PUT16(p, struct LookShape, bitmap, pool + l->shape[i].bitmap);
    }
    for (i = 0; i < LOOK_POINTERS; i++)
    {
        p = area + offsetof(struct Look, pointer[i]);
        PUT8(p, struct LookPointer, xoffset, l->pointer[i].x);
        PUT8(p, struct LookPointer, yoffset, l->pointer[i].y);
        for (k = 0; k < 2 * (LOOK_POINTER_ROWS + 2); k++)
            PUT16(p, struct LookPointer, data[k], l->pointer[i].data[k]);
    }
    p = area + images;
    for (k = 0; k < LOOKS * SIZES; k++)
        for (i = 0; i < IMAGES; i++)
        {
            const struct image *im = &l->image[k][i];

            if (!im->line)
                continue;
            PUT8(p, struct LookImage, which, g_images[i].which);
            PUT8(p, struct LookImage, size, k / SIZES << 4 | k % SIZES);
            put_box(p, offsetof(struct LookImage, width), offsetof(struct LookImage, dx),
                    offsetof(struct LookImage, dw), &im->box);
            for (s = 0; s < STATES; s++)
                PUT16(p, struct LookImage, state[s], pool + im->state[s]);
            PUT16(p, struct LookImage, rows, pool + im->rows);
            p += sizeof(struct LookImage);
        }
    p = area + menus;
    for (i = 0; i < l->menus; i++, p += sizeof(struct LookMenu))
    {
        PUT8(p, struct LookMenu, which, l->menu[i].which);
        put_box(p, offsetof(struct LookMenu, width), offsetof(struct LookMenu, dx), offsetof(struct LookMenu, dw),
                &l->menu[i].box);
        PUT16(p, struct LookMenu, bitmap, pool + l->menu[i].bitmap);
    }
    memcpy(area + pool, l->pool, l->pooled);
    return true;
}

/* look_pack(); missing (may be NULL) gets the first part that the file does not have, or nothing */
static bool pack(const char *text, size_t len, const uint8_t *base, uint8_t *area, size_t size,
                 char *err, size_t errlen, char missing[MISSING])
{
    struct look *l = calloc(1, sizeof(*l));
    char *copy = malloc(len + 1);
    uint8_t *packed = calloc(1, size + 1);
    bool ok;

    if (!l || !copy || !packed)
    {
        if (err && errlen)
            snprintf(err, errlen, "line 1: no memory");
        ok = false;
    }
    else
    {
        l->err = err;
        l->errlen = errlen;
        l->hash = 2166136261u;
        ok = copy_text(l, copy, text, len) && read_look(l) && check_whole(l) && list_rows(l);
        if (ok)
            find_missing(l);
        ok = ok && (!base || take_missing(l, base, size)) && (check_complete(l) || (base && damaged(l)))
            && put_look(l, packed, size);
        if (ok)
            memcpy(area, packed, size);
        if (missing)
            strcpy(missing, l->missing);
    }
    free(packed);
    free(copy);
    free(l);
    return ok;
}

bool look_pack(const char *text, size_t len, const uint8_t *base, uint8_t *area, size_t size,
               char *err, size_t errlen)
{
    return pack(text, len, base, area, size, err, errlen, NULL);
}

uint8_t *look_find_area(uint8_t *rom, size_t romsize, size_t *size)
{
    uint8_t *found = NULL;
    size_t i;

    for (i = 0; i + LXA_LOOK_MARK_SIZE <= romsize; i++)
        if (!memcmp(rom + i, LXA_LOOK_MARK, LXA_LOOK_MARK_SIZE))
        {
            if (found)
                return NULL;
            found = rom + i;
        }
    if (!found || !is_area(found, romsize - (found - rom)))
        return NULL;
    *size = GET16(found, struct Look, size);
    return found;
}

/* ------------------------------------------------------------------------ */
/* a file for the ROM                                                        */
/* ------------------------------------------------------------------------ */

/* why this is no file to read, or NULL */
static const char *unfit(const struct stat *st)
{
    if (S_ISDIR(st->st_mode))
        return "it is a directory";
    if (!S_ISREG(st->st_mode))
        return "it is no regular file";
    return st->st_size > MAX_FILE ? "it is larger than 1 MB" : NULL;
}

/* Reads the file into text, which has room for a byte more than MAX_FILE.
 * Returns why it cannot, or NULL.  Only a regular file is opened: opening a
 * FIFO would wait for its other end, and opening a device may do something. */
static const char *read_file(const char *path, char *text, size_t *len)
{
    const char *why = NULL;
    struct stat st;
    ssize_t got = 1;
    int fd;

    if (stat(path, &st) < 0)
        return strerror(errno);
    if ((why = unfit(&st)))
        return why;
    fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return strerror(errno);
    /* it may be another file now, or grow */
    why = fstat(fd, &st) < 0 ? strerror(errno) : unfit(&st);
    *len = 0;
    while (!why && got && *len <= MAX_FILE)
    {
        got = read(fd, text + *len, MAX_FILE + 1 - *len);
        if (got > 0)
            *len += got;
        else if (got < 0 && errno != EINTR)
            why = strerror(errno);
    }
    close(fd);
    return why || *len <= MAX_FILE ? why : "it is larger than 1 MB";
}

bool look_install(uint8_t *rom, size_t romsize, const char *path, char *err, size_t errlen)
{
    size_t size, len = 0;
    uint8_t *area = look_find_area(rom, romsize, &size);
    char *text = malloc(MAX_FILE + 1);
    char missing[MISSING] = "";
    const char *why;
    bool ok = false;

    if (!area)
        why = "this lxa.rom has no place for a look";
    else
        why = text ? read_file(path, text, &len) : "no memory";
    if (!why)
        ok = pack(text, len, area, area, size, err, errlen, missing);
    if ((why || ok) && err && errlen)
        snprintf(err, errlen, "%s", why ? why : missing);
    free(text);
    return ok;
}
