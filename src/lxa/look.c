/*
 * look.c - look files (look.h), their reader and packer.
 *
 * The format, version 1.  ASCII; lines end in LF, CR LF is read, too, and so
 * is a UTF-8 mark at the beginning.  A line that begins with # is a comment.
 *
 *   LXA-LOOK 1                                         the first line
 *   source <text>                                      where it comes from; once
 *   font <8|9> <xsize>x<ysize> baseline <n> style <n> flags <n> boldsmear <n> pri <n>
 *   glyph <code|default> [loc <offset> <width>]        then ysize rows of # and .
 *   image <NAME> <med|low|hi>[-old|-two] <state> <w>x<h> at <dx>,<dy> box <bw>x<bh>
 *                                                      then bh rows of roles, or
 *                                    ... same <state>  the rows of that state
 *   menu <MENUCHECK|AMIGAKEY> <w>x<h> at <dx>,<dy> box <bw>x<bh>    then rows of roles
 *   rows <NAME> <med|low> <height>: <n> <n> ...        the rows of an image stretched to that height
 *   shape <CYCLE|CHECK26X13> <w>x<h> [repeat <row>]    then h rows of # and .
 *   pointer <DEFAULT|BUSY> 16 offset <x>,<y>           then 16 rows of 16 digits 0 to 3
 *   end [<8 hex digits>]                               the last line
 *
 * The digits are the FNV-1a hash of all bytes before that line, with LF line
 * ends.  loc is tf_CharLoc's entry; without it a glyph gets a place behind all
 * others, or the place of an earlier glyph that looks the same.
 *
 * Programs and lxa's own code count on the sizes of 3.1's fonts and images,
 * so they must be those (g_images, g_fonts).
 */
#include "look.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../rom/lxa_look.h"

#define MAX_BOX 64              /* pixels of an image in either direction */
#define MAX_MENUS 255
#define MAX_COLUMNS 4096        /* of a font's strike */
#define SIZES 3                 /* med, low, hi: SYSISIZE_* */
#define LOOKS 3                 /* new, old, two colors: LXA_SYSI_LOOK flags, 0x10 each */
#define STATES 4
#define NOWHERE 0xffff          /* no place in the pool */

static const char ROLES[] = "-BSDFKLT";
static const char *const g_states[STATES] = { "normal", "selected", "inactive", "disabled" };
static const char *const g_sizes[SIZES] = { "med", "low", "hi" };
static const char *const g_looks[LOOKS] = { "", "-old", "-two" };
static const char *const g_shapes[LOOK_SHAPES] = { "CYCLE", "CHECK26X13" };
static const char *const g_pointers[LOOK_POINTERS] = { "DEFAULT", "BUSY" };

/* the images: SYSIA_Which and the sizes, which are the same in all looks */
static const struct
{
    const char *name;
    uint8_t which;
    bool stretches;             /* follows IA_Height: lxa_sysi_stretches() */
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

/* what the fonts must be, as a file says it */
static const char *const g_fonts[LOOK_FONTS] = {
    "font 8 8x8 baseline 6 style 0 flags 65 boldsmear 1 pri 10",
    "font 9 10x9 baseline 6 style 8 flags 73 boldsmear 1 pri 0",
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
    int xsize, ysize, baseline, style, flags, boldsmear, pri;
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

    bool source;
    struct font font[LOOK_FONTS];
    struct image image[LOOKS * SIZES][IMAGES];
    struct menu menu[MAX_MENUS];
    int menus;
    uint16_t rows[2][IMAGES][MAX_BOX + 1];      /* by size, image and height */
    int rows_line[2][IMAGES];                   /* of the last of them */
    struct { int line, width, height, repeat; uint16_t bitmap; } shape[LOOK_SHAPES];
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
    /* a row too many could be taken for a comment */
    if (l->end - l->next >= width && *l->next == '#' && strspn(l->next, "#.") == (size_t)width)
    {
        l->line++;
        return fail(l, "the picture has more than %d rows", height);
    }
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
    uint8_t rows[MAX_BOX];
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
    if (l->rows[s][i][height] != NOWHERE)
        return fail(l, "%s %s %d is there twice", name, size, height);
    for (y = 0; y < height; y++)
    {
        line += n;
        n = 0;
        if (sscanf(line, "%4d%n", &row, &n) != 1)
            return fail(l, "%d rows instead of %d", y, height);
        if (row < 0 || row >= g_images[i].height[s])
            return fail(l, "row %d: the image has rows 0 to %d", row, g_images[i].height[s] - 1);
        rows[y] = row;
    }
    if (line[n + strspn(line + n, " \t")])
        return fail(l, "more than %d rows", height);
    l->rows_line[s][i] = l->line;
    return pool_add(l, rows, height, &l->rows[s][i][height]);
}

static bool read_shape(struct look *l, const char *line)
{
    char name[16], cells[MAX_BOX * MAX_BOX];
    int i, k, w, h, repeat = -1, n = 0;

    sscanf(line, "shape %15s %4dx%4d%n repeat %4d%n", name, &w, &h, &n, &repeat, &n);
    if (!n || line[n])
        return fail(l, "not understood: shape <NAME> <w>x<h> [repeat <row>]");
    if ((i = find(name, g_shapes, LOOK_SHAPES)) < 0)
        return fail(l, "there is no shape %s", name);
    if (l->shape[i].line)
        return fail(l, "shape %s is there twice", name);
    if (i == LOOK_CYCLE && (w != 11 || h != 9 || repeat < 0 || repeat >= h))
        return fail(l, "shape CYCLE must be 11x9 repeat <0 to 8>");
    if (i == LOOK_CHECK26X13 && (w != 26 || h != 13 || repeat >= 0))
        return fail(l, "shape CHECK26X13 must be 26x13, without repeat");
    l->shape[i].line = l->line;
    l->shape[i].width = w;
    l->shape[i].height = h;
    l->shape[i].repeat = repeat < 0 ? 0 : repeat;
    if (!read_rows(l, cells, w, h, "#."))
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

/* the column of an earlier glyph that looks like cells, or the first one
 * behind all glyphs */
static int glyph_place(const struct font *f, const char *cells, int width)
{
    int g, y;

    for (g = 0; g < LOOK_GLYPHS; g++)
    {
        int x = f->loc[g] >> 16;

        if ((f->loc[g] & 0xffff) != (uint32_t)width)
            continue;
        for (y = 0; y < f->ysize && !memcmp(f->strike[y] + x, cells + y * width, width); y++)
            ;
        if (y == f->ysize)
            return x;
    }
    return f->columns;
}

static bool read_glyph(struct look *l, struct font *f, const char *line)
{
    char code[16], cells[16 * 16];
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
        width = f->xsize;
    else if (width < 1 || width > f->xsize || place < 0 || place + width > MAX_COLUMNS)
        return fail(l, "loc %d %d: the width must be 1 to %d, the end at most %d", place, width, f->xsize,
                    MAX_COLUMNS);
    if (!read_rows(l, cells, width, f->ysize, "#."))
        return false;
    if (!has_loc)
        place = glyph_place(f, cells, width);
    if (place + width > MAX_COLUMNS)
        return fail(l, "the glyphs are too wide together");
    for (y = 0; y < f->ysize; y++)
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
    int number, n = 0;
    struct font new = { 0 }, *f;

    sscanf(line, "font %4d %4dx%4d baseline %4d style %4d flags %4d boldsmear %4d pri %4d%n", &number, &new.xsize,
           &new.ysize, &new.baseline, &new.style, &new.flags, &new.boldsmear, &new.pri, &n);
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
    if (strcmp(line, g_fonts[number - 8]))
    {
        fail(l, "it must be as on 3.1: %s", g_fonts[number - 8]);
        return NULL;
    }
    *f = new;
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
    for (k = 0; k < 2; k++)
        for (i = 0; i < IMAGES; i++)
            if (l->rows_line[k][i] && !l->image[k][i].line)
                return fail_at(l, l->rows_line[k][i], "rows of image %s %s, which is not in the file",
                               g_images[i].name, g_sizes[k]);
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

/* base's packed bitmap of n pixels at place */
static bool take_picture(struct look *l, const uint8_t *base, unsigned place, int n, uint16_t *to)
{
    size_t bytes = 0;

    while (n > 0)
        n -= base[place + bytes++] >> 3;
    return pool_add(l, base + place, bytes, to);
}

static void take_font(struct font *f, const uint8_t *base, const uint8_t *from)
{
    const uint8_t *loc = base + GET16(from, struct LookFont, loc);
    const uint8_t *data = base + GET16(from, struct LookFont, data);
    int modulo = GET16(from, struct LookFont, modulo), i, x, y;

    f->line = 1;
    f->xsize = GET8(from, struct LookFont, xsize);
    f->ysize = GET8(from, struct LookFont, ysize);
    f->baseline = GET8(from, struct LookFont, baseline);
    f->style = GET8(from, struct LookFont, style);
    f->flags = GET8(from, struct LookFont, flags);
    f->boldsmear = GET8(from, struct LookFont, boldsmear);
    f->pri = GETS8(from, struct LookFont, pri);
    f->columns = modulo * 8;
    for (i = 0; i < LOOK_GLYPHS; i++)
        f->loc[i] = (uint32_t)get16(loc + 4 * i) << 16 | get16(loc + 4 * i + 2);
    for (y = 0; y < f->ysize; y++)
        for (x = 0; x < f->columns; x++)
            f->strike[y][x] = data[y * modulo + x / 8] >> (7 - x % 8) & 1 ? '#' : '.';
}

static struct box take_box(const uint8_t *from, size_t width, size_t dx, size_t dw)
{
    return (struct box){ from[width], from[width + 1], (int8_t)from[dx], (int8_t)from[dx + 1], from[dw], from[dw + 1] };
}

static int image_of(int which)
{
    int i;

    for (i = 0; g_images[i].which != which; i++)
        ;
    return i;
}

/* base is an area that look_pack() has made */
static bool take_missing(struct look *l, const uint8_t *base)
{
    const uint8_t *p;
    int i, k, s;

    for (i = 0; i < LOOK_FONTS; i++)
        if (!l->font[i].line)
            take_font(&l->font[i], base, base + offsetof(struct Look, font[i]));

    /* before the images: rows belong to the image that they are of */
    p = base + GET16(base, struct Look, rows);
    for (k = GET16(base, struct Look, rows_count); k > 0; k--, p += sizeof(struct LookRows))
    {
        int height = GET8(p, struct LookRows, height);

        i = image_of(GET8(p, struct LookRows, which));
        s = GET8(p, struct LookRows, size);
        if (!l->image[s][i].line
            && !pool_add(l, base + GET16(p, struct LookRows, rows), height, &l->rows[s][i][height]))
            return false;
    }
    p = base + GET16(base, struct Look, images);
    for (k = GET16(base, struct Look, image_count); k > 0; k--, p += sizeof(struct LookImage))
    {
        int size = GET8(p, struct LookImage, size);
        struct image *im = &l->image[(size >> 4) * SIZES + (size & 15)][image_of(GET8(p, struct LookImage, which))];

        if (im->line)
            continue;
        im->line = 1;
        im->box = take_box(p, offsetof(struct LookImage, width), offsetof(struct LookImage, dx),
                           offsetof(struct LookImage, dw));
        for (s = 0; s < STATES; s++)
            if (!take_picture(l, base, GET16(p, struct LookImage, state[s]), im->box.dw * im->box.dh, &im->state[s]))
                return false;
    }
    p = base + GET16(base, struct Look, menus);
    for (k = GET16(base, struct Look, menu_count); k > 0; k--, p += sizeof(struct LookMenu))
    {
        struct menu m = { .which = GET8(p, struct LookMenu, which) };

        m.box = take_box(p, offsetof(struct LookMenu, width), offsetof(struct LookMenu, dx),
                         offsetof(struct LookMenu, dw));
        if (find_menu(l, m.which, m.box.width, m.box.height))
            continue;
        if (l->menus == MAX_MENUS)
            return fail(l, "more than %d menu images", MAX_MENUS);
        if (!take_picture(l, base, GET16(p, struct LookMenu, bitmap), m.box.dw * m.box.dh, &m.bitmap))
            return false;
        l->menu[l->menus++] = m;
    }
    for (i = 0; i < LOOK_SHAPES; i++)
    {
        p = base + offsetof(struct Look, shape[i]);
        if (l->shape[i].line)
            continue;
        l->shape[i].line = 1;
        l->shape[i].width = GET8(p, struct LookShape, width);
        l->shape[i].height = GET8(p, struct LookShape, height);
        l->shape[i].repeat = GET8(p, struct LookShape, repeat);
        if (!take_picture(l, base, GET16(p, struct LookShape, bitmap), l->shape[i].width * l->shape[i].height,
                          &l->shape[i].bitmap))
            return false;
    }
    for (i = 0; i < LOOK_POINTERS; i++)
    {
        p = base + offsetof(struct Look, pointer[i]);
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

/* without a base everything must be in the file.  Rows are no part of their
 * own: an image without them is stretched evenly. */
static bool check_complete(struct look *l)
{
    int i, k, n;

    for (i = 0; i < LOOK_FONTS; i++)
        if (!l->font[i].line)
            return fail(l, "font %d is missing", 8 + i);
    for (k = 0; k < LOOKS * SIZES; k++)
        for (i = 0; i < IMAGES; i++)
            if (!l->image[k][i].line && !(g_images[i].menu && k / SIZES == 2))
                return fail(l, "image %s %s%s is missing", g_images[i].name, g_sizes[k % SIZES], g_looks[k / SIZES]);
    for (i = 0; i < IMAGES; i++)
    {
        for (n = 0; n < l->menus && l->menu[n].which != g_images[i].which; n++)
            ;
        if (g_images[i].menu && n == l->menus)
            return fail(l, "menu %s is missing", g_images[i].name);
    }
    for (i = 0; i < LOOK_SHAPES; i++)
        if (!l->shape[i].line)
            return fail(l, "shape %s is missing", g_shapes[i]);
    for (i = 0; i < LOOK_POINTERS; i++)
        if (!l->pointer[i].line)
            return fail(l, "pointer %s is missing", g_pointers[i]);
    return true;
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

static void put_font(const struct font *f, uint8_t *area, uint8_t *to, size_t loc, size_t data)
{
    int modulo = modulo_of(f), i, x, y;

    PUT8(to, struct LookFont, ysize, f->ysize);
    PUT8(to, struct LookFont, xsize, f->xsize);
    PUT8(to, struct LookFont, baseline, f->baseline);
    PUT8(to, struct LookFont, style, f->style);
    PUT8(to, struct LookFont, flags, f->flags);
    PUT8(to, struct LookFont, boldsmear, f->boldsmear);
    PUT8(to, struct LookFont, pri, f->pri);
    PUT16(to, struct LookFont, modulo, modulo);
    PUT16(to, struct LookFont, loc, loc);
    PUT16(to, struct LookFont, data, data);
    for (i = 0; i < LOOK_GLYPHS; i++)
    {
        put16(area + loc + 4 * i, f->loc[i] >> 16);
        put16(area + loc + 4 * i + 2, f->loc[i] & 0xffff);
    }
    for (y = 0; y < f->ysize; y++)
        for (x = 0; x < f->columns; x++)
            if (f->strike[y][x] == '#')
                area[data + y * modulo + x / 8] |= 0x80 >> x % 8;
}

/* writes everything into area, whose size bytes are 0 */
static bool put_look(struct look *l, uint8_t *area, size_t size)
{
    size_t loc = (sizeof(struct Look) + 3) & ~(size_t)3, at, images, menus, rows, pool, data[LOOK_FONTS];
    int i, k, s, image_count = 0, rows_count = 0;
    uint8_t *p;

    for (k = 0; k < LOOKS * SIZES; k++)
        for (i = 0; i < IMAGES; i++)
            image_count += l->image[k][i].line != 0;
    for (s = 0; s < 2; s++)
        for (i = 0; i < IMAGES; i++)
            for (k = 0; k <= MAX_BOX; k++)
                rows_count += l->rows[s][i][k] != NOWHERE;

    /* The fonts first and at the same place in every look: programs see these
     * addresses.  So topaz 8 has room for glyphs that are all different. */
    data[LOOK_TOPAZ8] = loc + LOOK_FONTS * 4 * LOOK_GLYPHS;
    at = modulo_of(&l->font[LOOK_TOPAZ8]);
    if (at < LOOK_GLYPHS + 1)
        at = LOOK_GLYPHS + 1;
    data[LOOK_TOPAZ9] = data[LOOK_TOPAZ8] + at * l->font[LOOK_TOPAZ8].ysize;
    images = data[LOOK_TOPAZ9] + modulo_of(&l->font[LOOK_TOPAZ9]) * l->font[LOOK_TOPAZ9].ysize;
    menus = images + image_count * sizeof(struct LookImage);
    rows = menus + l->menus * sizeof(struct LookMenu);
    pool = rows + rows_count * sizeof(struct LookRows);
    if (pool + l->pooled > size || size > 0xffff)
        return fail(l, "the look is too large: it needs %zu bytes, there are %zu", pool + l->pooled, size);

    memcpy(area, LXA_LOOK_MARK, LXA_LOOK_MARK_SIZE);
    PUT16(area, struct Look, size, size);
    PUT16(area, struct Look, used, pool + l->pooled);
    PUT16(area, struct Look, image_count, image_count);
    PUT16(area, struct Look, images, images);
    PUT16(area, struct Look, menu_count, l->menus);
    PUT16(area, struct Look, menus, menus);
    PUT16(area, struct Look, rows_count, rows_count);
    PUT16(area, struct Look, rows, rows);
    for (i = 0; i < LOOK_FONTS; i++)
        put_font(&l->font[i], area, area + offsetof(struct Look, font[i]), loc + i * 4 * LOOK_GLYPHS, data[i]);
    for (i = 0; i < LOOK_SHAPES; i++)
    {
        p = area + offsetof(struct Look, shape[i]);
        PUT8(p, struct LookShape, width, l->shape[i].width);
        PUT8(p, struct LookShape, height, l->shape[i].height);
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
    p = area + rows;
    for (s = 0; s < 2; s++)
        for (i = 0; i < IMAGES; i++)
            for (k = 0; k <= MAX_BOX; k++)
            {
                if (l->rows[s][i][k] == NOWHERE)
                    continue;
                PUT8(p, struct LookRows, which, g_images[i].which);
                PUT8(p, struct LookRows, size, s);
                PUT8(p, struct LookRows, height, k);
                PUT16(p, struct LookRows, rows, pool + l->rows[s][i][k]);
                p += sizeof(struct LookRows);
            }
    memcpy(area + pool, l->pool, l->pooled);
    return true;
}

static bool is_area(const uint8_t *p, size_t room)
{
    return room >= sizeof(struct Look) && !memcmp(p, LXA_LOOK_MARK, LXA_LOOK_MARK_SIZE)
        && GET16(p, struct Look, size) <= room && GET16(p, struct Look, size) >= GET16(p, struct Look, used)
        && GET16(p, struct Look, used) >= sizeof(struct Look);
}

bool look_pack(const char *text, size_t len, const uint8_t *base, uint8_t *area, size_t size,
               char *err, size_t errlen)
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
        memset(l->rows, 0xff, sizeof(l->rows));         /* NOWHERE */
        ok = copy_text(l, copy, text, len) && read_look(l) && check_whole(l);
        if (ok && base && !is_area(base, size))
            ok = fail(l, "lxa's own look, which has what this file leaves out, is damaged");
        ok = ok && (base ? take_missing(l, base) : check_complete(l)) && put_look(l, packed, size);
        if (ok)
            memcpy(area, packed, size);
    }
    free(packed);
    free(copy);
    free(l);
    return ok;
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
