/*
 * SaveLook - save the artwork of the AmigaOS it runs on as a look file for lxa
 *
 * Template: TO,QUIET/S
 *
 * The file (RAM:original.look) has the fonts topaz 8 and 9, the images of
 * sysiclass, two shapes of GadTools and the mouse pointers; src/lxa/look.h
 * describes the format, doc/look.md the use.  It runs on AmigaOS 2.04 and
 * later, on a 68000.
 *
 * Everything is drawn through public calls: fonts and images into a bitmap of
 * SaveLook's own, gadgets into a window on a screen of its own behind all
 * others.  In the DrawInfo that the images get, every pen has another number,
 * and each image is drawn on two grounds; so what a pixel is does not depend
 * on the Workbench, its colors, depth or fonts.  An image that a look file
 * cannot have is left out and named, never bent into shape: lxa then uses its
 * own.
 *
 * Return codes: 0 complete, 5 something was left out, 20 nothing was written.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/rdargs.h>
#include <diskfont/diskfont.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/sprite.h>
#include <graphics/text.h>
#include <intuition/intuition.h>
#include <intuition/imageclass.h>
#include <intuition/intuitionbase.h>
#include <intuition/preferences.h>
#include <intuition/screens.h>
#include <libraries/gadtools.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>
#include <clib/diskfont_protos.h>
#include <utility/tagitem.h>

/* No <inline/...> or <proto/...> here: with those a WORD is passed with whatever
 * is in the upper half of the register, and 3.1's GetDefPrefs() looks at that. */

#include <string.h>

#define VERSION "1.0"
static const char version[] __attribute__((used)) = "$VER: SaveLook " VERSION " (30.12.2026)";

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct GfxBase *GfxBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;
struct Library *GadToolsBase = NULL;
struct Library *DiskfontBase = NULL;

#define V37 37                          /* AmigaOS 2.04, the oldest that this runs on */
#define V39 39                          /* AmigaOS 3.0 */

#define DEFAULT_FILE "RAM:original.look"
#define SUFFIX 5                        /* ".new" or ".old" and the 0 */
#define MAX_NAME 256
#define MAX_FILE_NAME 30                /* the Fast File System cuts off what is longer */

static BOOL g_quiet;
static LONG g_rc;                       /* 5 when something was left out */
static WORD g_parts;                    /* what the file has */

/* why SaveLook must stop; the text for the user */
static const char *g_failed;
static LONG g_failed_code;              /* IoErr() for it, or 0 */

static void fail(const char *why, LONG code) {
    if (!g_failed) {
        g_failed = why;
        g_failed_code = code;
    }
}

/* TRUE: stop now, because of an error or Ctrl-C */
static BOOL stopped(void) {
    if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
        fail("Stopped", 0);
    return g_failed != NULL;
}

static BOOL g_in_line;                  /* the output is behind a text without its line's end */

/* progress: a text that begins a line, or a dot behind it */
static void say(const char *text) {
    if (!g_quiet) {
        if (g_in_line && *text != '.')
            PutStr((STRPTR)"\n");
        PutStr((STRPTR)text);
        Flush(Output());
        g_in_line = TRUE;
    }
}

static void end_line(void) {
    if (g_in_line)
        PutStr((STRPTR)"\n");
    g_in_line = FALSE;
}

static void left_out(const char *what, const char *more, const char *why) {
    end_line();
    Printf((STRPTR)"Left out: %s%s: %s\n", (LONG)what, (LONG)more, (LONG)why);
    g_rc = RETURN_WARN;
}

static const char g_no_memory[] = "there is not enough memory";
static const char g_no_library[] = "its library cannot be opened, perhaps for lack of memory";

/* Most calls that draw or make something do not say that they failed for lack of
 * memory, and some say nothing at all.  How much is free afterwards proves
 * nothing, because other programs run meanwhile.  So those calls go between
 * enough_memory() and Permit(): it finds ENOUGH, more than any of them needs, and
 * keeps the other programs from taking it.  FALSE: there is not so much, and
 * there is no Permit() to be called. */
#define ENOUGH 16384
static BOOL enough_memory(void) {
    APTR memory;

    Forbid();
    memory = AllocMem(ENOUGH, MEMF_CHIP);
    if (memory)
        FreeMem(memory, ENOUGH);
    else
        Permit();
    return memory != NULL;
}

/* ------------------------------------------------------------------------ */
/* the file                                                                  */
/* ------------------------------------------------------------------------ */

static BPTR g_file;
static UBYTE g_buffer[4096];
static WORD g_buffered;
static ULONG g_hash = 2166136261UL;     /* FNV-1a of everything put so far */

static void flush(void) {
    if (g_buffered && !g_failed && Write(g_file, g_buffer, g_buffered) != g_buffered)
        fail("The file cannot be written", IoErr());
    g_buffered = 0;
}

static void put_ch(char c) {
    ULONG h = g_hash ^ (UBYTE)c;

    /* h * 16777619, without a multiplication of 32 bits */
    g_hash = (h << 24) + (h << 8) + (ULONG)(UWORD)h * 0x93 + (((ULONG)(UWORD)(h >> 16) * 0x93) << 16);
    if (g_buffered == sizeof(g_buffer))
        flush();
    g_buffer[g_buffered++] = c;
}

static void put(const char *text) {
    while (*text)
        put_ch(*text++);
}

static void put_num(LONG n) {
    char digits[12];
    WORD i = sizeof(digits) - 1;

    digits[i] = 0;
    if (n < 0) {
        put_ch('-');
        n = -n;
    }
    do {
        digits[--i] = '0' + n % 10;
        n /= 10;
    } while (n);
    put(digits + i);
}

/* a number with text before it */
static void put_field(const char *text, LONG n) {
    put(text);
    put_num(n);
}

static void put_hash(void) {
    ULONG hash = g_hash;
    WORD shift;

    put("end ");
    for (shift = 28; shift >= 0; shift -= 4)
        put_ch("0123456789abcdef"[hash >> shift & 15]);
    put_ch('\n');
}

/* ------------------------------------------------------------------------ */
/* drawing and reading                                                       */
/* ------------------------------------------------------------------------ */

#define PLANES 4
#define FULL ((1 << PLANES) - 1)        /* the color with all bits: the second ground */
#define MAX_BOX 64                      /* of an image in either direction, in a look file */
#define MARGIN 2                        /* around an image that is looked at, too */
#define ORIGIN 8                        /* where images are drawn */
#define RASTER_W 96
#define RASTER_H 80
#define BITMAP_BYTES ((LONG)PLANES * RASTER_H * (RASTER_W / 8))
#define CELLS (MAX_BOX + 2 * MARGIN)

/* what a pixel is: 0 not drawn, or the number of the pen in the DrawInfo + 1 */
#define UNKNOWN 255                     /* drawn, but in none of the pens */
typedef UBYTE Cells[CELLS][CELLS];

static struct BitMap g_bitmap;
static struct RastPort g_rp;

static ULONG g_spread[PLANES][16];      /* four pixels of a plane as cells, which have that bit then */

static void init_spread(void) {
    WORD p, n, x;

    for (p = 0; p < PLANES; p++)
        for (n = 0; n < 16; n++)
            for (x = 0; x < 4; x++)
                if (n & 8 >> x)
                    ((UBYTE *)&g_spread[p][n])[x] = 1 << p;
}

/* Reads w x h pixels at x, y as numbers of colors.  With bit > 0 it is only the
 * first plane, which becomes that bit of what is in cells.  Every pixel of about
 * 5000 drawings goes through here: this takes a third of the time of a loop that
 * looks at the bits one by one. */
static void read_cells(Cells cells, WORD x, WORD y, WORD w, WORD h, WORD bit) {
    static ULONG line[2 * (RASTER_W / 8)];
    WORD first = bit, last = bit ? bit : PLANES - 1, bytes = ((x + w + 7) >> 3) - (x >> 3), row, p, n;
    LONG offset = (LONG)y * g_bitmap.BytesPerRow + (x >> 3);

    WaitBlit();
    for (row = 0; row < h; row++, offset += g_bitmap.BytesPerRow) {
        const UBYTE *pixels = (const UBYTE *)line + (x & 7);
        UBYTE *to = cells[row];

        for (p = first; p <= last; p++) {
            const UBYTE *from = g_bitmap.Planes[p - first] + offset;
            const ULONG *spread = g_spread[p];
            ULONG *four = line;

            for (n = bytes; n > 0; n--) {
                UBYTE byte = *from++;

                if (p == first) {
                    *four++ = spread[byte >> 4];
                    *four++ = spread[byte & 15];
                } else {
                    *four++ |= spread[byte >> 4];
                    *four++ |= spread[byte & 15];
                }
            }
        }
        if (!bit)
            memcpy(to, pixels, w);
        else
            for (n = w; n > 0; n--)
                *to++ |= *pixels++;
    }
}

/* The DrawInfo for the images: that of SaveLook's screen with these pens.  Pen n
 * is color n + 1; more than FULL - 1 pens no DrawInfo has. */
static struct DrawInfo g_dri;
static UWORD g_pens[FULL];

/* Images for two colors use only one bit of a pen.  They are drawn once for
 * every bit of the pens' numbers, and what was read is put together again. */
static struct DrawInfo g_bit_dri[PLANES];
static UWORD g_bit_pens[PLANES][FULL];

static const struct { const char *name; WORD size; } g_sizes[] = {
    { "med", SYSISIZE_MEDRES }, { "low", SYSISIZE_LOWRES }, { "hi", SYSISIZE_HIRES }
};
static const char *const g_looks[] = { "", "-old", "-two" };
enum { LOOK_NEW, LOOK_OLD, LOOK_TWO, LOOKS };
static const struct { const char *name; ULONG state; } g_states[] = {
    { "normal", IDS_NORMAL }, { "selected", IDS_SELECTED },
    { "inactive", IDS_INACTIVENORMAL }, { "disabled", IDS_DISABLED }
};
#define STATES 4

/* 3.1's images with the sizes that lxa needs them in, for med, low, hi */
static const struct {
    const char *name;
    UBYTE which;
    BOOL stretches;                     /* follows IA_Height */
    UBYTE width[3], height[3];
} g_images[] = {
    { "DEPTH",     DEPTHIMAGE,  TRUE,  { 24, 18, 24 }, { 11, 11, 11 } },
    { "ZOOM",      ZOOMIMAGE,   TRUE,  { 24, 18, 24 }, { 11, 11, 11 } },
    { "SIZE",      SIZEIMAGE,   FALSE, { 18, 13, 18 }, { 10, 11, 10 } },
    { "CLOSE",     CLOSEIMAGE,  TRUE,  { 20, 15, 20 }, { 11, 11, 11 } },
    { "SDEPTH",    SDEPTHIMAGE, TRUE,  { 23, 17, 23 }, { 11, 11, 11 } },
    { "LEFT",      LEFTIMAGE,   FALSE, { 16, 16, 23 }, { 10, 11, 22 } },
    { "UP",        UPIMAGE,     FALSE, { 18, 13, 23 }, { 11, 11, 22 } },
    { "RIGHT",     RIGHTIMAGE,  FALSE, { 16, 16, 23 }, { 10, 11, 22 } },
    { "DOWN",      DOWNIMAGE,   FALSE, { 18, 13, 23 }, { 11, 11, 22 } },
    { "CHECK",     CHECKIMAGE,  FALSE, { 26, 26, 26 }, { 11, 11, 11 } },
    { "MX",        MXIMAGE,     FALSE, { 17, 17, 17 }, { 9, 9, 9 } },
    { "MENUCHECK", MENUCHECK,   FALSE, { 15, 15, 15 }, { 8, 8, 8 } },
    { "AMIGAKEY",  AMIGAKEY,    FALSE, { 23, 23, 23 }, { 8, 8, 8 } },
};
#define IMAGES ((WORD)(sizeof(g_images) / sizeof(g_images[0])))

static BOOL is_menu_image(WORD i) {
    return g_images[i].which == MENUCHECK || g_images[i].which == AMIGAKEY;
}

/* an image of sysiclass, for each drawing that it needs */
struct Drawing {
    WORD count;                         /* 1, or up to PLANES for two colors */
    struct Image *im[PLANES];           /* they differ in their pens only */
    struct DrawInfo *dri[PLANES];
};

static void free_drawing(struct Drawing *d) {
    while (d->count > 0)
        DisposeObject(d->im[--d->count]);
}

/* height 0: as high as the image is by itself; for two colors the bits of the pens
 * from first on, count of them, are drawn.  Returns why it failed, or NULL. */
static const char *new_drawing(struct Drawing *d, WORD i, WORD size, WORD look, WORD height, WORD first, WORD count) {
    if (look != LOOK_TWO)
        count = 1;
    if (look == LOOK_OLD)
        g_dri.dri_Flags &= ~DRIF_NEWLOOK;
    else
        g_dri.dri_Flags |= DRIF_NEWLOOK;
    for (d->count = 0; d->count < count; d->count++) {
        struct DrawInfo *dri = look == LOOK_TWO ? &g_bit_dri[first + d->count] : &g_dri;
        struct Image *im;

        if (!enough_memory()) {
            free_drawing(d);
            return g_no_memory;
        }
        im = (struct Image *)NewObject(NULL, (STRPTR)"sysiclass", SYSIA_Which, g_images[i].which, SYSIA_Size,
                                       g_sizes[size].size, SYSIA_DrawInfo, (ULONG)dri,
                                       height ? IA_Height : TAG_IGNORE, height, TAG_END);
        Permit();
        if (!im) {
            free_drawing(d);
            return "it cannot be made";
        }
        d->im[d->count] = im;
        d->dri[d->count] = dri;
    }
    return NULL;
}

/* Draws the image on a ground of that color and reads w x h pixels at x, y of it.
 * FALSE: there is not enough memory. */
static BOOL draw_on(const struct Drawing *d, WORD state, UBYTE ground, Cells cells, WORD x, WORD y, WORD w, WORD h) {
    WORD n;

    for (n = 0; n < d->count; n++) {
        SetRast(&g_rp, d->count == 1 ? ground : ground & 1);
        if (!enough_memory())
            return FALSE;
        DrawImageState(&g_rp, d->im[n], ORIGIN, ORIGIN, g_states[state].state, d->dri[n]);
        Permit();
        read_cells(cells, ORIGIN + x, ORIGIN + y, w, h, n);
    }
    return TRUE;
}

/* What the image is, with MARGIN pixels around it; it fits into a box.  FALSE:
 * there is not enough memory. */
static BOOL draw_image(const struct Drawing *d, WORD state, Cells cells) {
    static Cells full;
    const struct Image *im = d->im[0];
    WORD w = im->Width + 2 * MARGIN, h = im->Height + 2 * MARGIN, x, y;

    if (!draw_on(d, state, 0, cells, im->LeftEdge - MARGIN, im->TopEdge - MARGIN, w, h)
        || !draw_on(d, state, FULL, full, im->LeftEdge - MARGIN, im->TopEdge - MARGIN, w, h))
        return FALSE;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            if (cells[y][x] ? cells[y][x] != full[y][x] || cells[y][x] == FULL : full[y][x] != FULL)
                cells[y][x] = UNKNOWN;
    return TRUE;
}

/* The place of the drawn pixels of n pictures of w x h pixels, in x, y, bw, bh.
 * FALSE: there are none. */
struct Box {
    WORD x, y, w, h;
};

static BOOL find_box(Cells *cells, WORD n, WORD w, WORD h, struct Box *b) {
    WORD x0 = w, y0 = h, x1 = -1, y1 = -1, x, y;

    while (n-- > 0)
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++)
                if (cells[n][y][x]) {
                    if (x < x0) x0 = x;
                    if (x > x1) x1 = x;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                }
    b->x = x0;
    b->y = y0;
    b->w = x1 - x0 + 1;
    b->h = y1 - y0 + 1;
    return x1 >= 0;
}

/* the letter of a pixel in a look file, 0 for a pen that a look file does not know */
static char role_of(UBYTE cell) {
    if (!cell)
        return '-';
    switch (cell - 1) {
        case TEXTPEN: return 'T';
        case SHINEPEN: return 'S';
        case SHADOWPEN: return 'D';
        case FILLPEN: return 'F';
        case BACKGROUNDPEN: return 'B';
        case BARDETAILPEN: return 'K';
        case BARBLOCKPEN: return 'L';
        default: return 0;
    }
}

/* why n pictures of the image cannot be in a look file, or NULL */
static const char *unfit(Cells *cells, WORD n, const struct Image *im, struct Box *b) {
    static char pen[] = "it uses pen ?? of the DrawInfo, which a look file cannot have";
    WORD x, y;

    if (!find_box(cells, n, im->Width + 2 * MARGIN, im->Height + 2 * MARGIN, b))
        return "it is empty";
    if (b->x < MARGIN - 1 || b->y < MARGIN - 1 || b->x + b->w > MARGIN + im->Width + 1
        || b->y + b->h > MARGIN + im->Height + 1 || b->w > MAX_BOX || b->h > MAX_BOX)
        return "it is larger than it says";
    while (n-- > 0)
        for (y = b->y; y < b->y + b->h; y++)
            for (x = b->x; x < b->x + b->w; x++) {
                UBYTE cell = cells[n][y][x];

                if (cell == UNKNOWN)
                    return "it is not only drawn in pens of the DrawInfo";
                if (!role_of(cell)) {
                    pen[12] = '0' + (cell - 1) / 10;
                    pen[13] = '0' + (cell - 1) % 10;
                    return pen;
                }
            }
    return NULL;
}

/* the size of an image, its place and the box, as image and menu lines have them */
static void put_place(const struct Image *im, const struct Box *b) {
    put_field(" ", im->Width);
    put_field("x", im->Height);
    put_field(" at ", im->LeftEdge + b->x - MARGIN);
    put_field(",", im->TopEdge + b->y - MARGIN);
    put_field(" box ", b->w);
    put_field("x", b->h);
}

/* ------------------------------------------------------------------------ */
/* fonts                                                                     */
/* ------------------------------------------------------------------------ */

#define LOCHAR 32
#define HICHAR 255

/* Topaz of the ROM, whatever fonts of that name are there besides.  It is never
 * closed, so nobody has to open it. */
static struct TextFont *rom_font(UWORD ysize) {
    struct TextFont *found = NULL;
    struct Node *n;

    Forbid();
    for (n = GfxBase->TextFonts.lh_Head; n->ln_Succ && !found; n = n->ln_Succ) {
        struct TextFont *tf = (struct TextFont *)n;

        if ((tf->tf_Flags & FPF_ROMFONT) && tf->tf_YSize == ysize && n->ln_Name && !strcmp(n->ln_Name, "topaz.font"))
            found = tf;
    }
    Permit();
    return found;
}

static const char *bad_font(const struct TextFont *tf, WORD xsize) {
    const ULONG *loc;
    WORD c;

    if (!tf)
        return "it is not in the ROM";
    loc = tf->tf_CharLoc;
    if (tf->tf_XSize != xsize || tf->tf_Baseline != 6 || tf->tf_LoChar != LOCHAR || tf->tf_HiChar != HICHAR
        || tf->tf_CharKern || tf->tf_CharSpace)
        return "it is not the font that lxa needs";
    for (c = 0; c <= HICHAR - LOCHAR + 1; c++)
        if (!(UWORD)loc[c] || (UWORD)loc[c] > (UWORD)xsize)
            return "a character has another width than lxa needs";
    return NULL;
}

static void save_font(WORD ysize, WORD xsize) {
    struct TextFont *tf = rom_font(ysize);
    const char *why = bad_font(tf, xsize);
    WORD c, x, y;

    if (why) {
        left_out("topaz ", ysize == 8 ? "8" : "9", why);
        return;
    }
    put_field("\nfont ", ysize);
    put_field(" ", tf->tf_XSize);
    put_field("x", tf->tf_YSize);
    put_field(" baseline ", tf->tf_Baseline);
    put_field(" style ", tf->tf_Style);
    put_field(" flags ", tf->tf_Flags);
    put_field(" boldsmear ", tf->tf_BoldSmear);
    put_field(" pri ", tf->tf_Message.mn_Node.ln_Pri);
    put_ch('\n');
    for (c = LOCHAR; c <= HICHAR + 1 && !stopped(); c++) {
        ULONG loc = ((const ULONG *)tf->tf_CharLoc)[c - LOCHAR];

        if (c > HICHAR)                 /* for characters that the font does not have */
            put("glyph default");
        else
            put_field("glyph ", c);
        put_field(" loc ", loc >> 16);
        put_field(" ", loc & 0xffff);
        put_ch('\n');
        for (y = 0; y < ysize; y++) {
            const UBYTE *row = (const UBYTE *)tf->tf_CharData + (LONG)y * tf->tf_Modulo;

            for (x = 0; x < (WORD)(loc & 0xffff); x++) {
                ULONG bit = (loc >> 16) + x;

                put_ch(row[bit >> 3] & 0x80 >> (bit & 7) ? '#' : '.');
            }
            put_ch('\n');
        }
    }
    g_parts++;
}

/* ------------------------------------------------------------------------ */
/* images                                                                    */
/* ------------------------------------------------------------------------ */

static Cells g_cells[STATES];

/* The images that are stretched, as they are at their own height, which is 11:
 * by look (new, two), size and image, all states one below the other. */
#define ROWS 11
#define COLUMNS 26
struct Kept {
    BOOL there;
    WORD x, y, w;                       /* the box's place in the image */
    UBYTE rows[STATES][ROWS][COLUMNS];
};
static struct Kept g_kept[2][3][5];     /* 5: the last image that stretches is the fifth */

static struct Kept *kept(WORD look, WORD size, WORD i) {
    return look != LOOK_OLD && g_images[i].stretches ? &g_kept[look == LOOK_TWO][size][i] : NULL;
}

static BOOL same_picture(Cells a, Cells b, const struct Box *box) {
    WORD y;

    for (y = box->y; y < box->y + box->h; y++)
        if (memcmp(&a[y][box->x], &b[y][box->x], box->w))
            return FALSE;
    return TRUE;
}

static void put_rows(Cells cells, const struct Box *b) {
    WORD x, y;

    for (y = b->y; y < b->y + b->h; y++) {
        for (x = b->x; x < b->x + b->w; x++)
            put_ch(role_of(cells[y][x]));
        put_ch('\n');
    }
}

/* draws the image in all states and puts it into the file, or tells why not */
static const char *save_drawing(const struct Drawing *d, WORD i, WORD size, WORD look) {
    const struct Image *im = d->im[0];
    struct Kept *keep = kept(look, size, i);
    const char *why;
    struct Box b;
    WORD s, first, y;

    if (im->Width != g_images[i].width[size] || im->Height != g_images[i].height[size])
        return "lxa needs it in another size";
    for (s = 0; s < STATES; s++)
        if (!draw_image(d, s, g_cells[s]))
            return g_no_memory;
    if ((why = unfit(g_cells, STATES, im, &b)))
        return why;
    if (keep && (b.y != MARGIN || b.h != ROWS || b.w > COLUMNS))
        return "it is not as high as it says";
    put_ch('\n');
    for (s = 0; s < STATES; s++) {
        put("image ");
        put(g_images[i].name);
        put_ch(' ');
        put(g_sizes[size].name);
        put(g_looks[look]);
        put_ch(' ');
        put(g_states[s].name);
        put_place(im, &b);
        for (first = 0; !same_picture(g_cells[first], g_cells[s], &b); first++)
            ;
        if (first < s) {
            put(" same ");
            put(g_states[first].name);
        }
        put_ch('\n');
        if (first == s)
            put_rows(g_cells[s], &b);
        for (y = 0; keep && y < ROWS; y++)
            memcpy(keep->rows[s][y], &g_cells[s][b.y + y][b.x], b.w);
    }
    if (keep) {
        keep->there = TRUE;
        keep->x = im->LeftEdge + b.x - MARGIN;
        keep->y = im->TopEdge;
        keep->w = b.w;
    }
    g_parts++;
    return NULL;
}

static void save_image(WORD i, WORD size, WORD look) {
    const char *why;
    struct Drawing d;
    char what[20];

    /* A look file has no menu images for two colors: they are the same.  Those
     * that AmigaOS 2 lacks are named once, by save_menus(). */
    if (is_menu_image(i) && (look == LOOK_TWO || IntuitionBase->LibNode.lib_Version < V39))
        return;
    if (!(why = new_drawing(&d, i, size, look, 0, 0, PLANES))) {
        why = save_drawing(&d, i, size, look);
        free_drawing(&d);
    }
    if (why) {
        strcpy(what, g_images[i].name);
        strcat(what, " ");
        strcat(what, g_sizes[size].name);
        left_out(what, g_looks[look], why);
    }
}

/* ------------------------------------------------------------------------ */
/* images stretched to other heights                                         */
/* ------------------------------------------------------------------------ */

#define MIN_HEIGHT 8
#define MAX_HEIGHT 20

/* are w cells of a drawing those of the row, or, with bit >= 0, that bit of them? */
static BOOL is_row(const UBYTE *cells, const UBYTE *row, WORD w, WORD bit) {
    if (bit < 0)
        return !memcmp(cells, row, w);
    while (w-- > 0)
        if (*cells++ != (*row++ >> bit & 1))
            return FALSE;
    return TRUE;
}

/* A bit of the pens in which the rows of an image for two colors that differ in
 * their pens differ, too, or -1 when there is none. */
static WORD telling_bit(const struct Kept *keep, WORD first) {
    WORD n, bit, a, b, s;

    for (n = 0; n < PLANES; n++) {
        bit = (first + n) % PLANES;
        for (a = 1; a < ROWS; a++)
            for (b = 0; b < a; b++) {
                BOOL differ = FALSE, seen = FALSE;

                for (s = 0; s < STATES && !seen; s++) {
                    const UBYTE *p = keep->rows[s][a], *q = keep->rows[s][b];
                    WORD x;

                    for (x = 0; x < keep->w && !seen; x++)
                        if (p[x] != q[x]) {
                            differ = TRUE;
                            seen = (p[x] ^ q[x]) >> bit & 1;
                        }
                }
                if (differ && !seen)
                    goto next;
            }
        return bit;
    next:;
    }
    return -1;
}

/* Narrows down which rows of the image, in all states of one look and size,
 * make up its rows at that height: may[y] has a bit for each that is possible.
 * For two colors one bit of the pens is drawn at each height, in turn, but only
 * one that tells the rows apart: the rows do not depend on the pens, and all bits
 * would take a 68000 half a minute more.  Where no bit does, all are drawn. */
static const char *match_rows(WORD i, WORD size, WORD look, WORD height, UWORD *may) {
    struct Kept *keep = kept(look, size, i);
    WORD bit = look == LOOK_TWO ? telling_bit(keep, height % PLANES) : -1;
    struct Drawing d;
    const char *why = new_drawing(&d, i, size, look, height, bit < 0 ? 0 : bit, bit < 0 ? PLANES : 1);
    WORD s, y, row;

    if (why)
        return why;
    for (s = 0; s < STATES; s++) {
        if (!draw_on(&d, s, 0, g_cells[0], keep->x, keep->y, keep->w, height)) {
            free_drawing(&d);
            return g_no_memory;
        }
        for (y = 0; y < height; y++)
            for (row = 0; row < ROWS; row++)
                if ((may[y] & 1 << row) && !is_row(g_cells[0][y], keep->rows[s][row], keep->w, bit))
                    may[y] &= ~(1 << row);
    }
    free_drawing(&d);
    return NULL;
}

/* Finds the rows of an image at one height, for med (and hi) or low, or returns why
 * it cannot.  Where several rows fit, all images together say which are the
 * same; when one of them was left out, only a row that fits alone is certain. */
static const char *find_rows(WORD i, WORD size, WORD height, UBYTE *rows) {
    UWORD may[MAX_HEIGHT];
    const char *why;
    BOOL all = TRUE;
    WORD y, s, look, row = 0;

    for (y = 0; y < height; y++)
        may[y] = (1 << ROWS) - 1;
    for (look = LOOK_NEW; look <= LOOK_TWO; look += LOOK_TWO - LOOK_NEW)
        for (s = size; s < 3; s += 2)   /* med and hi, or low alone */
            if (kept(look, s, i)->there) {
                if ((why = match_rows(i, s, look, height, may)))
                    return why;
            } else
                all = FALSE;
    for (y = 0; y < height; y++) {
        while (row < ROWS && !(may[y] & 1 << row))
            row++;
        if (row == ROWS)
            return "they are not made of the image's rows";
        if (!all && (may[y] & (may[y] - 1)))
            return "an image that they are made of was left out";
        rows[y] = row;
    }
    return NULL;
}

/* all heights of an image, or none */
static void save_rows(WORD i, WORD size) {
    static UBYTE rows[MAX_HEIGHT + 1][MAX_HEIGHT];
    WORD height, y;
    const char *why;

    for (height = MIN_HEIGHT; height <= MAX_HEIGHT; height++) {
        if (stopped())
            return;
        if (height != ROWS && (why = find_rows(i, size, height, rows[height]))) {
            left_out(g_images[i].name, size ? " low in other heights" : " med in other heights", why);
            return;
        }
    }
    for (height = MIN_HEIGHT; height <= MAX_HEIGHT; height++) {
        if (height == ROWS)
            continue;
        put("rows ");
        put(g_images[i].name);
        put_ch(' ');
        put(g_sizes[size].name);
        put_field(" ", height);
        put_ch(':');
        for (y = 0; y < height; y++)
            put_field(" ", rows[height][y]);
        put_ch('\n');
    }
}

static void save_stretched(void) {
    WORD i, size;

    put_ch('\n');
    for (i = 0; i < IMAGES; i++)
        for (size = 0; g_images[i].stretches && size < 2; size++) {
            save_rows(i, size);
            say(".");
        }
}

/* ------------------------------------------------------------------------ */
/* the images of menus in the sizes of fonts                                 */
/* ------------------------------------------------------------------------ */

/* one of them, in the order of the file */
struct MenuPicture {
    struct MenuPicture *next;
    WORD i;                             /* the image */
    struct Image im;                    /* its size and place */
    struct Box box;
    UBYTE cells[0];                     /* of the box */
};
static struct MenuPicture *g_menus;
static WORD g_no_room;                  /* sizes for which lxa has none */

/* The sizes of the check mark for the fonts of Workbench 3.1; the Amiga key's
 * width is twice that minus 7.  lxa's area for artwork has room for these. */
static const UBYTE g_wb_sizes[][2] = {
    { 13, 8 }, { 14, 9 }, { 15, 8 }, { 16, 9 }, { 16, 11 }, { 17, 8 }, { 18, 8 }, { 18, 10 }, { 18, 11 }, { 18, 13 },
    { 20, 8 }, { 21, 8 }, { 21, 13 }, { 22, 8 }, { 22, 10 }, { 22, 13 }, { 22, 18 }, { 23, 14 }, { 25, 10 },
    { 26, 12 }, { 26, 14 }, { 27, 13 }, { 27, 17 }, { 27, 18 }
};
#define MORE_ROOM 3000                  /* bytes of it for other sizes */
static LONG g_more_room = MORE_ROOM;

static BOOL is_wb_size(WORD i, const struct Image *im) {
    WORD w = g_images[i].which == AMIGAKEY ? (im->Width + 7) / 2 : im->Width, n;

    for (n = 0; n < (WORD)(sizeof(g_wb_sizes) / sizeof(g_wb_sizes[0])); n++)
        if (g_wb_sizes[n][0] == w && g_wb_sizes[n][1] == im->Height)
            return TRUE;
    return FALSE;
}

/* the bytes that a picture needs in lxa: its entry and one for every run */
static LONG room_for(const struct MenuPicture *m) {
    LONG n = (LONG)m->box.w * m->box.h, at, bytes = 12;
    WORD run = 0;

    for (at = 0; at < n; at++) {
        if (!run || run == 31 || m->cells[at] != m->cells[at - 1]) {
            bytes++;
            run = 0;
        }
        run++;
    }
    return bytes;
}

/* the link to the size's place in the list; it is there when *link has it */
static struct MenuPicture **find_menu(WORD i, const struct Image *im) {
    struct MenuPicture **link = &g_menus, *m;

    while ((m = *link) && (m->i < i || (m->i == i && (m->im.Width < im->Width
           || (m->im.Width == im->Width && m->im.Height < im->Height)))))
        link = &m->next;
    return link;
}

static BOOL is_menu(const struct MenuPicture *m, WORD i, const struct Image *im) {
    return m && m->i == i && m->im.Width == im->Width && m->im.Height == im->Height;
}

static ULONG menu_bytes(const struct Box *b) {
    return sizeof(struct MenuPicture) + (LONG)b->w * b->h;
}

/* Keeps a menu image if its size is new.  Returns why it cannot, or NULL. */
static const char *keep_drawing(const struct Drawing *d, WORD i) {
    const struct Image *im = d->im[0];
    struct MenuPicture **link = find_menu(i, im), *m;
    const char *why;
    struct Box b;
    WORD y;

    if (is_menu(*link, i, im))
        return NULL;
    if (im->Width < 1 || im->Height < 1 || im->Width > MAX_BOX || im->Height > MAX_BOX) {
        g_no_room++;
        return NULL;
    }
    if (!draw_image(d, 0, g_cells[0]))
        return g_no_memory;
    if ((why = unfit(g_cells, 1, im, &b)))
        return why;
    m = AllocMem(menu_bytes(&b), MEMF_ANY);
    if (!m)
        return g_no_memory;
    m->i = i;
    m->im = *im;
    m->box = b;
    for (y = 0; y < b.h; y++)
        memcpy(m->cells + y * b.w, &g_cells[0][b.y + y][b.x], b.w);
    if (!is_wb_size(i, im)) {
        LONG room = room_for(m);

        if (room > g_more_room) {
            g_no_room++;
            FreeMem(m, menu_bytes(&b));
            return NULL;
        }
        g_more_room -= room;
    }
    m->next = *link;
    *link = m;
    return NULL;
}

/* one line about a font: its name and size, and what is with it */
static void say_font(const char *begin, const struct TextAttr *ta, const char *why) {
    end_line();
    Printf((STRPTR)"%s%s %ld: %s\n", (LONG)begin, (LONG)ta->ta_Name, ta->ta_YSize, (LONG)why);
}

/* both images in the sizes for the font */
static void keep_menus(struct TextFont *tf, const struct TextAttr *ta) {
    struct TextFont *before = g_dri.dri_Font;
    struct Drawing d;
    const char *why;
    WORD i;

    g_dri.dri_Font = tf;
    for (i = 0; i < IMAGES; i++)
        if (is_menu_image(i)) {
            if (!(why = new_drawing(&d, i, 0, LOOK_NEW, 0, 0, 1))) {
                why = keep_drawing(&d, i);
                free_drawing(&d);
            }
            if (why) {
                say_font(g_images[i].which == AMIGAKEY ? "Left out: AMIGAKEY for " : "Left out: MENUCHECK for ", ta, why);
                g_rc = RETURN_WARN;
            }
        }
    g_dri.dri_Font = before;
}

/* a font of a contents file in FONTS: */
struct FontSize {
    struct FontSize *next;
    struct TextAttr ta;
    char name[0];
};
static struct FontSize *g_fonts;

static void free_fonts(void) {
    struct FontSize *f;

    while ((f = g_fonts)) {
        g_fonts = f->next;
        FreeMem(f, sizeof(*f) + strlen(f->name) + 1);
    }
}

/* what a call of dos.library has failed for */
static const char *dos_fault(void) {
    static char text[80];
    LONG code = IoErr();

    if (code == ERROR_NO_FREE_STORE)
        return g_no_memory;
    Fault(code, NULL, (STRPTR)text, sizeof(text));
    return text;
}

/* the file's name in the first drawer of FONTS: that has it */
static const char *in_fonts(const char *name) {
    static char path[6 + MAXFONTPATH] = "FONTS:";

    strcpy(path + 6, name);
    return path;
}

/* Puts the fonts of a contents file into the list; its drawer is the current one.
 * Returns why some may be missing, or NULL. */
static const char *read_contents(const char *name) {
    static struct FontContentsHeader header;
    static struct FontContents fc;
    static const char short_file[] = "its file is too short";
    BPTR file = Open((STRPTR)name, MODE_OLDFILE);
    const char *why = NULL;
    LONG got;

    if (!file)
        return dos_fault();
    got = Read(file, &header, sizeof(header));
    if (got != sizeof(header))
        why = got < 0 ? dos_fault() : short_file;
    else if (header.fch_FileID == FCH_ID || header.fch_FileID == TFCH_ID || header.fch_FileID == OFCH_ID)
        /* (or it is no font) */
        while (!why && header.fch_NumEntries-- > 0) {
            struct FontSize *f;
            BPTR lock;

            got = Read(file, &fc, sizeof(fc));
            if (got != sizeof(fc)) {
                why = got < 0 ? dos_fault() : short_file;
                break;
            }
            /* Not outline fonts, which have any size: those that somebody drew */
            if (!(fc.fc_Flags & FPF_DESIGNED))
                continue;
            f = AllocMem(sizeof(*f) + strlen(name) + 1, MEMF_ANY);
            if (!f) {
                why = g_no_memory;
                break;
            }
            strcpy(f->name, name);
            f->ta.ta_Name = (STRPTR)f->name;
            f->ta.ta_YSize = fc.fc_YSize;
            f->ta.ta_Style = fc.fc_Style & ~FSF_TAGGED;         /* a TextAttr has no tags */
            f->ta.ta_Flags = fc.fc_Flags;
            f->next = g_fonts;
            g_fonts = f;
            /* The file may be in any drawer of FONTS:.  A size whose file the disk lacks is
             * no loss: lxa has the images for the fonts of Workbench 3.1. */
            fc.fc_FileName[MAXFONTPATH - 1] = 0;
            lock = Lock((STRPTR)in_fonts((char *)fc.fc_FileName), SHARED_LOCK);
            if (lock)
                UnLock(lock);
            else if (IoErr() == ERROR_OBJECT_NOT_FOUND) {
                say_font("Not there: the font ", &f->ta, "its file is missing");
                g_fonts = f->next;
                FreeMem(f, sizeof(*f) + strlen(name) + 1);
            }
        }
    Close(file);
    return why;
}

static BOOL is_contents_file(const char *name) {
    static const char end[] = ".font";
    WORD at = strlen(name) - 5, n;

    for (n = 0; at > 0 && end[n]; n++)
        if ((name[at + n] | 0x20) != end[n])
            return FALSE;
    return at > 0;
}

/* Whether an earlier drawer of FONTS: has a contents file of that name, too: then
 * nobody gets a font of this one.  Its drawer is the current one.  Returns why that
 * is not known, or NULL. */
static const char *is_hidden(const char *name, BOOL *hidden) {
    BPTR this, first;
    const char *why = NULL;

    this = Lock((STRPTR)name, SHARED_LOCK);
    first = this ? Lock((STRPTR)in_fonts(name), SHARED_LOCK) : 0;
    if (first)
        *hidden = SameLock(this, first) != LOCK_SAME;
    else
        why = dos_fault();
    UnLock(first);
    UnLock(this);
    return why;
}

/* All fonts of a drawer of FONTS:, the first one or a later one.  Returns why some may
 * be missing, or NULL. */
static const char *read_drawer(BPTR drawer, BOOL later, struct FileInfoBlock *fib) {
    BPTR before;
    const char *why;

    if (!Examine(drawer, fib))
        return dos_fault();
    before = CurrentDir(drawer);
    while (!stopped() && ExNext(drawer, fib))
        if (fib->fib_DirEntryType < 0 && is_contents_file((char *)fib->fib_FileName)) {
            const char *name = (char *)fib->fib_FileName;
            BOOL hidden = FALSE;

            why = later ? is_hidden(name, &hidden) : NULL;
            if (hidden) {
                end_line();
                Printf((STRPTR)"Not used: a second %s: AmigaOS takes the one of an earlier drawer of FONTS:\n", (LONG)name);
            } else if (why || (why = read_contents(name)))
                left_out("the menu images for ", name, why);
        }
    why = g_failed || IoErr() == ERROR_NO_MORE_ENTRIES ? NULL : dos_fault();
    CurrentDir(before);
    return why;
}

/* All fonts on the disk.  AvailFonts() knows them, too, but does not tell when it
 * leaves out some for lack of memory; here every call says whether it failed.
 * Returns why some may be missing, or NULL. */
static const char *read_fonts(void) {
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    struct DevProc *dp = NULL;
    const char *why = NULL;
    BOOL later = FALSE;

    if (!fib)
        return g_no_memory;
    while (!why && !stopped() && (dp = GetDeviceProc((STRPTR)"FONTS:", dp))) {  /* each drawer of the assign */
        BPTR drawer = dp->dvp_Lock ? DupLock(dp->dvp_Lock) : Lock((STRPTR)"FONTS:", SHARED_LOCK);

        why = drawer ? read_drawer(drawer, later, fib) : dos_fault();
        UnLock(drawer);
        later = TRUE;
        if (!(dp->dvp_Flags & DVPF_ASSIGN))
            break;
        SetIoErr(0);
    }
    if (!dp && IoErr() && IoErr() != ERROR_NO_MORE_ENTRIES)
        why = dos_fault();
    FreeDeviceProc(dp);
    FreeDosObject(DOS_FIB, fib);
    return why;
}

/* the menu images for one font of the list */
static void keep_font(const struct TextAttr *ta) {
    struct TextFont *tf;
    LONG code;

    SetIoErr(0);
    tf = OpenDiskFont((struct TextAttr *)ta);
    code = IoErr();
    if (tf && tf->tf_YSize == ta->ta_YSize && (tf->tf_Style & ~FSF_TAGGED) == ta->ta_Style)
        keep_menus(tf, ta);
    else {                              /* or it is another one, which was easier to have */
        say_font("Left out: the menu images for ", ta,
                 code == ERROR_NO_FREE_STORE ? g_no_memory : "it cannot be loaded, perhaps for lack of memory");
        g_rc = RETURN_WARN;
    }
    if (tf)
        CloseFont(tf);
}

static void save_menus(void) {
    struct TextFont *tf;
    struct MenuPicture *m;
    struct FontSize *f;
    const char *why;
    WORD n;

    if (IntuitionBase->LibNode.lib_Version < V39) {
        left_out("MENUCHECK and AMIGAKEY", "", "this AmigaOS does not have them");
        return;
    }
    for (n = 8; n <= 9; n++)
        if ((tf = rom_font(n))) {
            struct TextAttr ta = { (STRPTR)"topaz.font", n, 0, 0 };

            keep_menus(tf, &ta);
        }
    if ((why = DiskfontBase ? read_fonts() : g_no_library))
        left_out("MENUCHECK and AMIGAKEY", " in the sizes of the disk's fonts", why);
    for (f = g_fonts; f && !stopped(); f = f->next)
        keep_font(&f->ta);
    free_fonts();
    for (n = 0, m = g_menus; m && !stopped(); m = m->next, n++) {
        WORD x, y;

        put("\nmenu ");
        put(g_images[m->i].name);
        put_place(&m->im, &m->box);
        put_ch('\n');
        for (y = 0; y < m->box.h; y++) {
            for (x = 0; x < m->box.w; x++)
                put_ch(role_of(m->cells[y * m->box.w + x]));
            put_ch('\n');
        }
        g_parts++;
    }
    if (!g_quiet) {
        Printf((STRPTR)" %ld sizes", n);
        if (g_no_room)
            Printf((STRPTR)", %ld more for which lxa has no room", g_no_room);
        g_in_line = TRUE;
    }
}

static void free_menus(void) {
    struct MenuPicture *m;

    while ((m = g_menus)) {
        g_menus = m->next;
        FreeMem(m, menu_bytes(&m->box));
    }
}

/* ------------------------------------------------------------------------ */
/* shapes of GadTools                                                        */
/* ------------------------------------------------------------------------ */

static struct TextAttr g_topaz = { (STRPTR)"topaz.font", 8, 0, FPF_ROMFONT };
static struct Screen *g_screen;
static struct Window *g_window;
static APTR g_visual;

/* where a gadget is in the window, and the pixels around it that are looked at */
#define GADGET_X 8
#define GADGET_Y 4
#define SCREEN_PLANES 3
#define SCREEN_TEXT 1                   /* the color of TEXTPEN there, and of nothing else */
static UWORD g_screen_pens[] = { 7, 6, SCREEN_TEXT, 2, 3, 4, 5, 0, 6, 7, 6, 7, (UWORD)~0 };

static BOOL open_screen(void) {
    struct DrawInfo *dri;
    WORD i, n;

    g_screen = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 64, SA_Depth, SCREEN_PLANES, SA_DisplayID, HIRES_KEY,
                              SA_Font, (ULONG)&g_topaz, SA_Pens, (ULONG)g_screen_pens, SA_Type, CUSTOMSCREEN,
                              SA_Behind, TRUE, SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_END);
    if (!g_screen || !(dri = GetScreenDrawInfo(g_screen)))
        return FALSE;
    g_dri = *dri;
    FreeScreenDrawInfo(g_screen, dri);
    for (i = 0; i < FULL; i++)
        g_pens[i] = i + 1;
    g_dri.dri_Pens = g_pens;
    g_dri.dri_Depth = PLANES;
    for (n = 0; n < PLANES; n++) {
        for (i = 0; i < FULL; i++)
            g_bit_pens[n][i] = g_pens[i] >> n & 1;
        g_bit_dri[n] = g_dri;
        g_bit_dri[n].dri_Pens = g_bit_pens[n];
        g_bit_dri[n].dri_Depth = 1;
        g_bit_dri[n].dri_Flags |= DRIF_NEWLOOK;
    }
    if (GadToolsBase && !(g_visual = GetVisualInfoA(g_screen, NULL)))
        return FALSE;
    g_window = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)g_screen, WA_Left, 0, WA_Top, 0, WA_Width, 200,
                              WA_Height, 64, WA_Borderless, TRUE, WA_Backdrop, TRUE, WA_SmartRefresh, TRUE,
                              WA_Activate, FALSE, WA_RMBTrap, TRUE, TAG_END);
    return g_window != NULL;
}

static void close_screen(void) {
    if (g_window)
        CloseWindow(g_window);
    if (g_visual)
        FreeVisualInfo(g_visual);
    if (g_screen)
        CloseScreen(g_screen);
}

/* Draws a gadget and reads where it has TEXTPEN: 1 in cells, w x h of them.  Returns
 * why it failed, or NULL. */
static const char *draw_gadget(ULONG kind, WORD w, WORD h, const struct TagItem *tags, Cells cells) {
    struct NewGadget ng;
    struct Gadget *list = NULL, *g;
    WORD x, y;

    memset(&ng, 0, sizeof(ng));
    ng.ng_LeftEdge = GADGET_X;
    ng.ng_TopEdge = GADGET_Y;
    ng.ng_Width = w;
    ng.ng_Height = h;
    ng.ng_TextAttr = &g_topaz;
    ng.ng_VisualInfo = g_visual;
    if (!enough_memory())
        return g_no_memory;
    g = CreateGadgetA(kind, CreateContext(&list), &ng, (struct TagItem *)tags);
    if (g) {
        SetRast(g_window->RPort, 0);
        AddGList(g_window, list, -1, -1, NULL);
        RefreshGList(list, g_window, NULL, -1);
        GT_RefreshWindow(g_window, NULL);
    }
    Permit();
    if (g) {
        for (y = 0; y < h; y++)
            for (x = 0; x < w && x < CELLS; x++)
                cells[y][x] = ReadPixel(g_window->RPort, GADGET_X + x, GADGET_Y + y) == SCREEN_TEXT;
        RemoveGList(g_window, list, -1);
    }
    FreeGadgets(list);
    return g ? NULL : "there is no such gadget";
}

static void put_shape(Cells cells, WORD x, WORD y, WORD w, WORD h) {
    WORD i, j;

    for (j = 0; j < h; j++) {
        for (i = 0; i < w; i++)
            put_ch(cells[y + j][x + i] ? '#' : '.');
        put_ch('\n');
    }
    g_parts++;
}

/* the glyph of a cycle gadget: its place in the gadget and size at the smallest
 * height that shows it whole */
#define CYCLE_X 6
#define CYCLE_Y 2
#define CYCLE_W 11
#define CYCLE_H 9
#define CYCLE_ALL 20                    /* the part of the gadget that is the glyph's */
#define CYCLE_GADGET (CYCLE_H + 5)
#define CYCLE_HIGHER 10                 /* heights that are looked at */

static const char *save_cycle(void) {
    static const STRPTR labels[] = { (STRPTR)" ", NULL };
    static const struct TagItem tags[] = { { GTCY_Labels, (ULONG)labels }, { TAG_END, 0 } };
    UWORD may = (1 << CYCLE_H) - 1;     /* the rows that may be the one that is repeated */
    struct Box b;
    WORD more, row, y, repeat;
    const char *why;

    if (!GadToolsBase)
        return g_no_library;
    if ((why = draw_gadget(CYCLE_KIND, 80, CYCLE_GADGET, tags, g_cells[0])))
        return why;
    if (!find_box(g_cells, 1, CYCLE_ALL, CYCLE_GADGET, &b))
        return "it is empty";
    if (b.x < CYCLE_X || b.y < CYCLE_Y || b.x + b.w > CYCLE_X + CYCLE_W || b.y + b.h > CYCLE_Y + CYCLE_H)
        return "it has another size or place than lxa needs";
    for (more = 1; more <= CYCLE_HIGHER; more++) {
        if ((why = draw_gadget(CYCLE_KIND, 80, CYCLE_GADGET + more, tags, g_cells[1])))
            return why;
        for (row = 0; row < CYCLE_H; row++)
            for (y = 0; y < CYCLE_H + more; y++) {
                WORD from = y <= row ? y : y <= row + more ? row : y - more;

                if (memcmp(&g_cells[0][CYCLE_Y + from][CYCLE_X], &g_cells[1][CYCLE_Y + y][CYCLE_X], CYCLE_W))
                    may &= ~(1 << row);
            }
    }
    for (repeat = 0; repeat < CYCLE_H && !(may & 1 << repeat); repeat++)
        ;
    if (repeat == CYCLE_H)
        return "it does not grow by repeating one of its rows";
    put_field("\nshape CYCLE ", CYCLE_W);
    put_field("x", CYCLE_H);
    put_field(" repeat ", repeat);
    put_ch('\n');
    put_shape(g_cells[0], CYCLE_X, CYCLE_Y, CYCLE_W, CYCLE_H);
    return NULL;
}

/* the check mark of a checkbox that is scaled to the height for topaz 8 */
static const char *save_check(void) {
    static const struct TagItem tags[] = { { GTCB_Checked, TRUE }, { GTCB_Scaled, TRUE }, { TAG_END, 0 } };
    const char *why;
    struct Box b;

    if (!GadToolsBase)
        return g_no_library;
    if (GadToolsBase->lib_Version < V39)
        return "this AmigaOS does not have it";
    if ((why = draw_gadget(CHECKBOX_KIND, 26, 13, tags, g_cells[0])))
        return why;
    if (!find_box(g_cells, 1, 26, 13, &b))
        return "it is empty";
    put("\nshape CHECK26X13 26x13\n");
    put_shape(g_cells[0], 0, 0, 26, 13);
    return NULL;
}

/* ------------------------------------------------------------------------ */
/* mouse pointers                                                            */
/* ------------------------------------------------------------------------ */

#define POINTER_ROWS 16

/* puts a pointer as SetPointer() takes it into the file, behind the two words for
 * its place */
static const char *put_pointer(const char *name, const UWORD *words, WORD x, WORD y) {
    WORD row, bit;

    if (x < -16 || x > 0 || y < -16 || y > 0)
        return "its hot spot is not in the picture";
    put("\npointer ");
    put(name);
    put_field(" ", POINTER_ROWS);
    put_field(" offset ", x);
    put_field(",", y);
    put_ch('\n');
    for (row = 0; row < POINTER_ROWS; row++, words += 2) {
        for (bit = 15; bit >= 0; bit--)
            put_ch('0' + (words[0] >> bit & 1) + 2 * (words[1] >> bit & 1));
        put_ch('\n');
    }
    g_parts++;
    return NULL;
}

static struct Preferences g_prefs;      /* those of a new system, whatever the user has set */

/* The sprite of the mouse pointer, or NULL if it is not 16 x POINTER_ROWS pixels */
static struct SimpleSprite *pointer_sprite(void) {
    struct SimpleSprite *s = GfxBase->SimpleSprites ? GfxBase->SimpleSprites[0] : NULL;

    return s && s->posctldata && s->height == POINTER_ROWS && ((struct ExtSprite *)s)->es_wordwidth == 1 ? s : NULL;
}

/* Where the hot spot of the busy pointer is, which g_window shows: SetPointer()
 * puts a pointer with the same offset at the same place.  1: not found, because
 * the user has moved the mouse meanwhile. */
static WORD busy_offset(UWORD *image) {
    const struct SimpleSprite *s = pointer_sprite();
    UWORD x, y;
    WORD offset;

    if (!s)
        return 1;
    x = s->x;
    y = s->y;
    for (offset = 0; offset >= -16; offset--) {
        SetPointer(g_window, image, POINTER_ROWS, 16, offset, 0);
        if ((s = pointer_sprite()) && s->x == x && s->y == y)
            return offset;
    }
    return 1;
}

/* TRUE when g_window is the active one, for which it waits a while */
static BOOL activate(void) {
    WORD ticks;

    if (IntuitionBase->ActiveWindow != g_window)
        ActivateWindow(g_window);
    for (ticks = 0; ticks < 50 && IntuitionBase->ActiveWindow != g_window; ticks++)
        Delay(1);
    return IntuitionBase->ActiveWindow == g_window;
}

#define POINTER_BYTES (2 * POINTER_ROWS * sizeof(UWORD))

/* Shows the busy pointer and looks at it: its pixels, and its offset, which is 1 when
 * that was not found.  Returns why it was not to be seen, or NULL. */
static const char *look_at_busy_pointer(UWORD *words, WORD *offset, UWORD *image) {
    const struct SimpleSprite *s;

    if (!enough_memory())
        return g_no_memory;
    SetWindowPointer(g_window, WA_BusyPointer, TRUE, TAG_END);
    if ((s = pointer_sprite())) {
        memcpy(words, s->posctldata + 2, POINTER_BYTES);
        *offset = busy_offset(image);
    }
    Permit();
    return s ? NULL : "it has another size than lxa needs";
}

static const char g_disturbed[] = "another window became the active one, or the mouse was moved";

/* The busy pointer has no call that hands it out, but SetWindowPointer() shows it,
 * and what is shown is in the sprite that GfxBase names: its pixels and place.
 * For that the window must be the active one for a moment.  The user may activate
 * another window or move the mouse meanwhile, so it counts only when two looks
 * one after the other agree and the window was active all the time. */
static const char *save_busy_pointer(void) {
    static UWORD words[POINTER_BYTES / sizeof(UWORD)], again[POINTER_BYTES / sizeof(UWORD)];
    const UWORD *normal = g_prefs.PointerMatrix + 2;
    const char *why = NULL;
    const struct SimpleSprite *s;
    UWORD *image;
    WORD tries, offset, offset_again;

    if (IntuitionBase->LibNode.lib_Version < V39)
        return "this AmigaOS does not have it";
    image = AllocMem(sizeof(g_prefs.PointerMatrix), MEMF_CHIP | MEMF_CLEAR);
    if (!image)
        return g_no_memory;
    for (tries = 0; tries < 10; tries++) {
        if (tries)
            Delay(5);
        ClearPointer(g_window);
        why = g_disturbed;
        if (!activate())
            continue;
        s = pointer_sprite();
        if (!s) {
            why = "the mouse pointer cannot be looked at";
            continue;
        }
        if (memcmp(s->posctldata + 2, normal, POINTER_BYTES)) {
            why = "the mouse pointers were changed in the Pointer preferences";
            continue;
        }
        if ((why = look_at_busy_pointer(words, &offset, image))
            || (why = look_at_busy_pointer(again, &offset_again, image)))
            continue;
        why = g_disturbed;
        if (IntuitionBase->ActiveWindow == g_window && offset <= 0 && offset == offset_again
            && !memcmp(words, again, POINTER_BYTES) && memcmp(words, normal, POINTER_BYTES)) {
            why = NULL;
            break;
        }
    }
    ClearPointer(g_window);
    FreeMem(image, sizeof(g_prefs.PointerMatrix));
    return why ? why : put_pointer("BUSY", words, offset, 0);
}

/* ------------------------------------------------------------------------ */

static void put_version(const char *name, const struct Library *lib) {
    put(name);
    put_field(" ", lib->lib_Version);
    put_field(".", lib->lib_Revision);
}

static void save_look(void) {
    WORD look, size, i;
    const char *why;

    put("LXA-LOOK 1\nsource saved by SaveLook " VERSION " on ");
    put_version("exec", &SysBase->LibNode);
    put_version(", graphics", &GfxBase->LibNode);
    put_version(", intuition", &IntuitionBase->LibNode);
    put_ch('\n');

    say("Fonts of the ROM ...");
    save_font(8, 8);
    save_font(9, 10);
    say("Images of windows and gadgets ");
    for (look = 0; look < LOOKS; look++)
        for (size = 0; size < 3; size++) {
            for (i = 0; i < IMAGES && !stopped(); i++)
                save_image(i, size, look);
            say(".");
        }
    if (stopped())
        return;
    say("Images of menus for all fonts ...");
    save_menus();
    if (stopped())
        return;
    say("Images for larger fonts ");
    save_stretched();
    if (stopped())
        return;
    say("Gadgets and mouse pointers ...");
    if ((why = save_cycle()))
        left_out("the arrow", " of cycle gadgets", why);
    if ((why = save_check()))
        left_out("the check mark", " of scaled checkboxes", why);
    GetDefPrefs(&g_prefs, sizeof(g_prefs));
    if ((why = put_pointer("DEFAULT", g_prefs.PointerMatrix + 2, g_prefs.XOffset, g_prefs.YOffset)))
        left_out("the mouse pointer", "", why);
    if ((why = save_busy_pointer()))
        left_out("the busy pointer", "", why);
    put_hash();
    flush();
}

static BOOL open_all(void) {
    UBYTE *planes;
    WORD p;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", V37);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", V37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", V37);
    DiskfontBase = OpenLibrary((STRPTR)"diskfont.library", 36);
    if (!GfxBase || !IntuitionBase) {
        fail("There is no graphics.library or intuition.library 37", 0);
        return FALSE;
    }
    init_spread();
    InitBitMap(&g_bitmap, PLANES, RASTER_W, RASTER_H);
    planes = AllocMem(BITMAP_BYTES, MEMF_CHIP | MEMF_CLEAR);
    if (planes)
        for (p = 0; p < PLANES; p++)
            g_bitmap.Planes[p] = planes + (LONG)p * RASTER_H * g_bitmap.BytesPerRow;
    InitRastPort(&g_rp);
    g_rp.BitMap = &g_bitmap;
    if (!planes) {
        fail("There is not enough memory", 0);
        return FALSE;
    }
    if (!open_screen()) {
        fail("The screen to draw on cannot be opened, perhaps for lack of memory", 0);
        return FALSE;
    }
    return TRUE;
}

static void close_all(void) {
    free_fonts();
    free_menus();
    if (IntuitionBase)
        close_screen();
    if (g_bitmap.Planes[0]) {
        WaitBlit();
        FreeMem(g_bitmap.Planes[0], BITMAP_BYTES);
    }
    CloseLibrary(DiskfontBase);
    CloseLibrary(GadToolsBase);
    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
}

/* Why what has that name cannot be replaced, or 0: a drawer, even an empty one,
 * which could be deleted, or a protected file. */
static LONG not_replaceable(const char *name) {
    static struct FileInfoBlock fib __attribute__((aligned(4)));
    BPTR lock = Lock((STRPTR)name, SHARED_LOCK);
    LONG why = 0;

    if (lock) {
        if (!Examine(lock, &fib))
            why = IoErr();
        else
            why = fib.fib_DirEntryType > 0 ? ERROR_OBJECT_WRONG_TYPE
                : fib.fib_Protection & FIBF_DELETE ? ERROR_DELETE_PROTECTED : 0;
        UnLock(lock);
    }
    return why;
}

/* A name beside that one which nobody has: name.new, name.ne1, ... name.ne9.  FALSE:
 * there is none, or it cannot be found out. */
static BOOL free_name(char *free, const char *name, const char *suffix) {
    WORD n;

    for (n = 0; n < 10; n++) {
        BPTR lock;
        LONG code;

        strcpy(free, name);
        strcat(free, suffix);
        if (n)
            free[strlen(free) - 1] = '0' + n;
        lock = Lock((STRPTR)free, SHARED_LOCK);
        if (lock)
            UnLock(lock);
        else if ((code = IoErr()) == ERROR_OBJECT_NOT_FOUND)
            return TRUE;
        else if (code != ERROR_OBJECT_IN_USE) {
            fail("The file cannot be written", code);
            return FALSE;
        }
    }
    fail("There are too many files with that name and \".new\" or \".old\" behind it", 0);
    return FALSE;
}

static char g_new_name[MAX_NAME + SUFFIX], g_old_name[MAX_NAME + SUFFIX];

/* Puts the finished file in the place of an older one, which has another name
 * until that is done: whatever fails, it is there again. */
static void replace(const char *name) {
    BOOL older = Rename((STRPTR)name, (STRPTR)g_old_name), there = TRUE;
    LONG code = older ? 0 : IoErr();

    if (code == ERROR_OBJECT_NOT_FOUND)
        code = there = 0;               /* there was none */
    if (!code && !Rename((STRPTR)g_new_name, (STRPTR)name))
        code = IoErr();
    else if (older && !DeleteFile((STRPTR)g_old_name)) {
        code = IoErr();
        Rename((STRPTR)name, (STRPTR)g_new_name);
    }
    if (!code)
        return;
    if (older && !Rename((STRPTR)g_old_name, (STRPTR)name)) {
        end_line();
        Printf((STRPTR)"The old file is \"%s\" now.\n", (LONG)g_old_name);
    }
    fail(there ? "The old file cannot be replaced" : "The file cannot get its name", code);
    DeleteFile((STRPTR)g_new_name);
}

/* writes the file under another name and renames it when it is complete */
static void save_to(const char *name) {
    LONG why_not;

    if (strlen(name) >= MAX_NAME || strlen((char *)FilePart((STRPTR)name)) > MAX_FILE_NAME - (SUFFIX - 1)) {
        fail("The file's name is too long", 0);
        return;
    }
    if ((why_not = not_replaceable(name))) {
        fail(why_not == ERROR_OBJECT_WRONG_TYPE ? "TO must be the name of a file" : "The old file cannot be replaced",
             why_not);
        return;
    }
    if (!free_name(g_new_name, name, ".new") || !free_name(g_old_name, name, ".old"))
        return;
    g_file = Open((STRPTR)g_new_name, MODE_NEWFILE);
    if (!g_file) {
        fail("The file cannot be written", IoErr());
        return;
    }
    if (open_all())
        save_look();
    close_all();
    if (!g_parts)
        fail("Nothing could be saved", 0);
    if (!Close(g_file))
        fail("The file cannot be written", IoErr());
    if (g_failed)
        DeleteFile((STRPTR)g_new_name);
    else
        replace(name);
}

int main(int argc, char **argv) {
    static const char too_old[] = "SaveLook needs AmigaOS 2.04 (Kickstart 37) or later.\n";
    struct Process *me = (struct Process *)FindTask(NULL);
    LONG args[2] = { 0, 0 };
    const char *name = DEFAULT_FILE;
    struct RDArgs *rda = NULL;
    APTR window = me->pr_WindowPtr;
    BPTR console = 0, output = 0;

    (void)argv;
    if (SysBase->LibNode.lib_Version < V37) {
        if (argc)
            Write(Output(), (APTR)too_old, sizeof(too_old) - 1);
        return RETURN_FAIL;
    }
    if (argc) {
        rda = ReadArgs((STRPTR)"TO,QUIET/S", args, NULL);
        if (!rda) {
            PrintFault(IoErr(), (STRPTR)"SaveLook");
            return RETURN_FAIL;
        }
        if (args[0])
            name = (const char *)args[0];
        g_quiet = args[1] != 0;
    } else {                            /* started from the Workbench */
        console = Open((STRPTR)"CON:0/20/600/120/SaveLook/AUTO/CLOSE/WAIT", MODE_NEWFILE);
        if (!console)
            return RETURN_FAIL;
        output = SelectOutput(console);
    }
    me->pr_WindowPtr = (APTR)-1;        /* a full or protected disk is an error, no question */
    save_to(name);
    me->pr_WindowPtr = window;
    end_line();
    if (g_failed) {
        Printf((STRPTR)"SaveLook: %s", (LONG)g_failed);
        if (g_failed_code)
            PrintFault(g_failed_code, (STRPTR)"");
        else
            PutStr((STRPTR)".\n");
        g_rc = RETURN_FAIL;
    } else if (!g_quiet)
        Printf((STRPTR)"%s is %s.\n", (LONG)name, (LONG)(g_rc ? "saved, without what was left out" : "complete"));
    if (rda)
        FreeArgs(rda);
    if (console) {
        SelectOutput(output);
        Close(console);
    }
    return g_rc;
}
