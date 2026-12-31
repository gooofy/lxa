/*
 * Unit Tests for look files (look.c), with lxa's own one, src/look/default.look
 *
 *   test_look <default.look> [<lxa.rom>]
 */

#include "unity.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "look.h"
#include "../../src/rom/lxa_look.h"

static const char *g_look_path, *g_rom_path;
static char *g_text;                    /* default.look */
static size_t g_len;
static uint8_t g_area[LXA_LOOK_SIZE];   /* the same, packed */
static char g_err[256];

/* New memory is full of '#', which is a part of pictures: a read behind a text
 * goes on, into what the sanitizer guards. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "malloc_fill_byte=35:max_malloc_fill_size=1048576";
}

void setUp(void) {}
void tearDown(void) {}

/* an assertion of Unity's does not end the test; without this it cannot go on */
static void need(bool ok, const char *what)
{
    if (ok)
        return;
    printf("%s: FAIL: %s\n", Unity.CurrentTestName, what);
    exit(1);
}

static char *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    char *bytes = malloc(1 << 20);

    need(f != NULL, path);
    *len = fread(bytes, 1, 1 << 20, f);
    need(*len < 1 << 20, path);
    fclose(f);
    bytes[*len] = 0;
    return bytes;
}

/* packs from and to memory that ends where the text and the area do, for the
 * address sanitizer */
static bool pack(const char *text, size_t len, const uint8_t *base, uint8_t *area, size_t size)
{
    char *t = malloc(len ? len : 1);
    uint8_t *a = malloc(size), *b = base ? malloc(size) : NULL;
    size_t i;
    bool ok;

    memcpy(t, text, len);
    memset(a, 0xa5, size);
    if (b)
        memcpy(b, base, size);
    g_err[0] = 0;
    ok = look_pack(t, len, b, a, size, g_err, sizeof(g_err));
    for (i = 0; !ok && i < size; i++)
        TEST_ASSERT_TRUE_MESSAGE(a[i] == 0xa5, "the area was changed");
    if (ok)
        TEST_ASSERT_EQUAL_STRING("", g_err);
    if (ok && area)
        memcpy(area, a, size);
    free(t);
    free(a);
    free(b);
    return ok;
}

/* the text with the first old behind the first after replaced by new */
static char *changed(const char *after, const char *old, const char *new)
{
    char *at = strstr(g_text, after), *out = malloc(g_len + strlen(new) + 1);

    need(at != NULL, after);
    at = strstr(at, old);
    need(at != NULL, old);
    sprintf(out, "%.*s%s%s", (int)(at - g_text), g_text, new, at + strlen(old));
    return out;
}

static int line_of(const char *text, const char *at)
{
    int line = 1;

    for (; text < at; text++)
        line += *text == '\n';
    return line;
}

/* packing text fails in the given line, for a reason with these words */
static void refused(const char *text, int line, const char *reason)
{
    char expected[32];

    TEST_ASSERT_FALSE_MESSAGE(pack(text, strlen(text), NULL, NULL, LXA_LOOK_SIZE), reason);
    snprintf(expected, sizeof(expected), "line %d: ", line);
    TEST_ASSERT_TRUE_MESSAGE(!strncmp(expected, g_err, strlen(expected)), g_err);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(g_err, reason), g_err);
}

/* a change of the text, which is refused in its own line + more */
static void refused_change(const char *after, const char *old, const char *new, int more, const char *reason)
{
    char *text = changed(after, old, new);

    refused(text, line_of(g_text, strstr(strstr(g_text, after), old)) + more, reason);
    free(text);
}

/* ------------------------------------------------------------------------ */
/* the packed area, read back as the ROM does                                */
/* ------------------------------------------------------------------------ */

static unsigned u16(const uint8_t *area, size_t at)
{
    need(at + 2 <= LXA_LOOK_SIZE, "a place outside of the area");
    return area[at] << 8 | area[at + 1];
}

#define FIELD(type, field) offsetof(struct type, field)

/* the pixels of a packed bitmap */
static void look_unpack_bitmap(const uint8_t *area, size_t at, int n, char *cells)
{
    while (n > 0)
    {
        int run = at < LXA_LOOK_SIZE ? area[at] >> 3 : 0;

        need( run > 0 && run <= n, "a run that is too long");
        memset(cells, "-BSDFKLT"[area[at++] & 7], run);
        cells += run;
        n -= run;
    }
    *cells = 0;
}

static void look_unpack_glyph(const uint8_t *area, int font, int glyph, char *cells)
{
    size_t f = FIELD(Look, font[font]);
    size_t loc = u16(area, f + FIELD(LookFont, loc)) + 4 * glyph, data = u16(area, f + FIELD(LookFont, data));
    int modulo = u16(area, f + FIELD(LookFont, modulo)), x0 = u16(area, loc), width = u16(area, loc + 2), x, y;

    need(x0 + width <= modulo * 8, "a glyph outside of the strike");
    for (y = 0; y < area[f + FIELD(LookFont, ysize)]; y++)
        for (x = x0; x < x0 + width; x++)
            *cells++ = area[data + y * modulo + x / 8] >> (7 - x % 8) & 1 ? '#' : '.';
    *cells = 0;
}

/* the entry of a table whose first bytes are key */
static size_t look_unpack_entry(const uint8_t *area, size_t count, size_t table, size_t size, const uint8_t *key,
                                size_t keysize)
{
    size_t at = u16(area, table);
    int i;

    for (i = u16(area, count); i > 0; i--, at += size)
        if (!memcmp(area + at, key, keysize))
            return at;
    need(false, "no such entry");
    return 0;
}

/* the rows of an image stretched to height, NULL: not in its list */
static const uint8_t *look_unpack_rows(const uint8_t *area, int which, int size, int height)
{
    const uint8_t key[] = { which, size };
    size_t at = u16(area, look_unpack_entry(area, FIELD(Look, image_count), FIELD(Look, images),
                                            sizeof(struct LookImage), key, sizeof(key)) + FIELD(LookImage, rows));

    for (; at < LXA_LOOK_SIZE && area[at]; at += 1 + area[at])
        if (area[at] == height)
            return area + at + 1;
    need(at < LXA_LOOK_SIZE, "rows without an end");
    return NULL;
}

static int which_of(const char *name)
{
    static const char *const names[] = { "DEPTH", "ZOOM", "SIZE", "CLOSE", "", "SDEPTH", "", "", "", "", "LEFT", "UP",
                                         "RIGHT", "DOWN", "CHECK", "MX", "MENUCHECK", "AMIGAKEY" };
    int i;

    for (i = 0; strcmp(names[i], name); i++)
        need(i < 17, name);
    return i;
}

static int state_of(const char *name)
{
    return *name == 'n' ? 0 : *name == 's' ? 1 : *name == 'i' ? 2 : 3;
}

/* the picture that follows line, without line ends */
static const char *picture(const char *line, int height, char *cells)
{
    line = strchr(line, '\n') + 1;
    for (; height > 0; height--)
    {
        size_t n = strcspn(line, "\n");

        memcpy(cells, line, n);
        cells += n;
        line += n + 1;
    }
    *cells = 0;
    return line;
}

/* everything that text says is in area; -> the number of parts */
static int compare(const char *text, const uint8_t *area)
{
    char want[64 * 64 + 1], got[64 * 64 + 1], name[16], size[16], state[16], same[16];
    char shown[LOOK_FONTS][LOOK_GLYPHS] = { { 0 } };
    int font = 0, parts = 0, ysize = 0, i, n;
    int w, h, dx, dy, dw, dh, a, b, c, d;
    const char *line;

    for (line = text; *line; line = *line ? strchr(line, '\n') + 1 : line)
    {
        const uint8_t *e;

        parts++;
        *same = 0;
        if (sscanf(line, "font %d %dx%d baseline %d style %d flags %d boldsmear %d pri %d", &font, &w, &ysize, &a, &b,
                   &c, &d, &i) == 8)
        {
            const uint8_t want_font[] = { ysize, w, a, b, c, d, i, 0 };

            font -= 8;
            TEST_ASSERT_EQUAL_MEMORY(want_font, area + FIELD(Look, font[font]), 8);
        }
        else if ((n = sscanf(line, "glyph %15s loc %d %d", name, &a, &w)) == 1 || n == 3)
        {
            size_t loc = u16(area, FIELD(Look, font[font]) + FIELD(LookFont, loc));

            i = *name == 'd' ? 224 : atoi(name) - 32;
            shown[font][i] = 1;
            if (n == 3)         /* else the packer has found a place, and the glyph is there */
            {
                TEST_ASSERT_EQUAL_INT(a, u16(area, loc + 4 * i));
                TEST_ASSERT_EQUAL_INT(w, u16(area, loc + 4 * i + 2));
            }
            line = picture(line, ysize, want) - 1;
            look_unpack_glyph(area, font, i, got);
            TEST_ASSERT_EQUAL_STRING_MESSAGE(want, got, name);
        }
        else if (sscanf(line, "image %15s %15s %15s %dx%d at %d,%d box %dx%d same %15s", name, size, state, &w, &h,
                        &dx, &dy, &dw, &dh, same) >= 9)
        {
            const uint8_t key[] = { which_of(name), (*size == 'm' ? 0 : *size == 'l' ? 1 : 2)
                                    + (strstr(size, "-old") ? 16 : 0) + (strstr(size, "-two") ? 32 : 0),
                                    w, h, dx, dy, dw, dh };
            size_t at = look_unpack_entry(area, FIELD(Look, image_count), FIELD(Look, images),
                                          sizeof(struct LookImage), key, sizeof(key));
            unsigned bitmap = u16(area, at + FIELD(LookImage, state[state_of(state)]));

            if (*same)
                TEST_ASSERT_EQUAL_INT(u16(area, at + FIELD(LookImage, state[state_of(same)])), bitmap);
            else
            {
                line = picture(line, dh, want) - 1;
                look_unpack_bitmap(area, bitmap, dw * dh, got);
                TEST_ASSERT_EQUAL_STRING_MESSAGE(want, got, name);
            }
        }
        else if (sscanf(line, "menu %15s %dx%d at %d,%d box %dx%d", name, &w, &h, &dx, &dy, &dw, &dh) == 7)
        {
            const uint8_t key[] = { which_of(name), w, h, dx, dy, dw, dh };
            size_t at = look_unpack_entry(area, FIELD(Look, menu_count), FIELD(Look, menus), sizeof(struct LookMenu),
                                          key, sizeof(key));

            line = picture(line, dh, want) - 1;
            look_unpack_bitmap(area, u16(area, at + FIELD(LookMenu, bitmap)), dw * dh, got);
            TEST_ASSERT_EQUAL_STRING_MESSAGE(want, got, name);
        }
        else if (sscanf(line, "rows %15s %15s %d:%n", name, size, &h, &n) == 3)
        {
            const uint8_t *rows = look_unpack_rows(area, which_of(name), *size == 'l', h);

            need(rows != NULL, "no such rows");
            for (i = 0, line += n; i < h; i++, line += n)
            {
                TEST_ASSERT_EQUAL_INT(1, sscanf(line, "%d%n", &a, &n));
                TEST_ASSERT_EQUAL_INT(a, rows[i]);
            }
        }
        else if (sscanf(line, "shape %15s %dx%d%n repeat %d", name, &w, &h, &n, &a) >= 3)
        {
            e = area + FIELD(Look, shape[*name == 'C' && name[1] == 'Y' ? LOOK_CYCLE : LOOK_CHECK26X13]);
            TEST_ASSERT_EQUAL_INT(w, e[FIELD(LookShape, width)]);
            TEST_ASSERT_EQUAL_INT(h, e[FIELD(LookShape, height)]);
            if (line[n] == ' ')
                TEST_ASSERT_EQUAL_INT(a, e[FIELD(LookShape, repeat)]);
            line = picture(line, h, want) - 1;
            for (i = 0; want[i]; i++)
                want[i] = want[i] == '#' ? 'T' : '-';
            look_unpack_bitmap(area, u16(e, FIELD(LookShape, bitmap)), w * h, got);
            TEST_ASSERT_EQUAL_STRING(want, got);
        }
        else if (sscanf(line, "pointer %15s %d offset %d,%d", name, &h, &dx, &dy) == 4)
        {
            e = area + FIELD(Look, pointer[*name == 'B' ? LOOK_BUSY_POINTER : LOOK_DEFAULT_POINTER]);
            TEST_ASSERT_EQUAL_INT(dx, (int8_t)e[FIELD(LookPointer, xoffset)]);
            TEST_ASSERT_EQUAL_INT(dy, (int8_t)e[FIELD(LookPointer, yoffset)]);
            line = picture(line, h, want) - 1;
            for (i = 0; i < 16 * h; i++)
            {
                size_t words = FIELD(LookPointer, data[2 + i / 16 * 2]);

                got[i] = '0' + (u16(e, words) >> (15 - i % 16) & 1) + 2 * (u16(e, words + 2) >> (15 - i % 16) & 1);
            }
            got[i] = 0;
            TEST_ASSERT_EQUAL_STRING(want, got);
            /* the words around the rows, for the sprite's place and its end */
            TEST_ASSERT_EQUAL_INT(0, u16(e, FIELD(LookPointer, data[0])) + u16(e, FIELD(LookPointer, data[1]))
                                     + u16(e, FIELD(LookPointer, data[34])) + u16(e, FIELD(LookPointer, data[35])));
        }
        else
            parts--;
        line += *line == '\n' ? 0 : strcspn(line, "\n");
    }
    for (font = 0; font < LOOK_FONTS; font++)
        for (i = 0; i < LOOK_GLYPHS; i++)
            TEST_ASSERT_TRUE(shown[font][i]);
    return parts;
}

/* ------------------------------------------------------------------------ */

void test_everything_comes_back(void)
{
    /* 2 fonts of 225 glyphs, 111 images in 4 states, 48 menu images, 96
     * stretched heights, 2 shapes, 2 pointers */
    TEST_ASSERT_EQUAL_INT(2 + 2 * 225 + 4 * 111 + 48 + 96 + 2 + 2, compare(g_text, g_area));
}

void test_area(void)
{
    size_t font;
    unsigned used = u16(g_area, FIELD(Look, used)), i;

    TEST_ASSERT_EQUAL_MEMORY(LXA_LOOK_MARK, g_area, 16);
    TEST_ASSERT_EQUAL_INT(LXA_LOOK_SIZE, u16(g_area, FIELD(Look, size)));
    TEST_ASSERT_TRUE(used <= LXA_LOOK_SIZE);
    for (i = used; i < LXA_LOOK_SIZE; i++)
        TEST_ASSERT_EQUAL_INT(0, g_area[i]);
    for (i = 0; i < LOOK_FONTS; i++)
    {
        font = FIELD(Look, font[i]);
        TEST_ASSERT_EQUAL_INT(0, u16(g_area, font + FIELD(LookFont, loc)) % 4);
        TEST_ASSERT_EQUAL_INT(0, u16(g_area, font + FIELD(LookFont, data)) % 2);
        TEST_ASSERT_EQUAL_INT(0, u16(g_area, font + FIELD(LookFont, modulo)) % 2);
    }
}

void test_line_ends_and_utf8_mark(void)
{
    char *text = malloc(2 * g_len + 4), *t = text;
    uint8_t area[LXA_LOOK_SIZE];
    size_t i;

    t += sprintf(t, "\xef\xbb\xbf");
    for (i = 0; i < g_len; i++)
    {
        if (g_text[i] == '\n')
            *t++ = '\r';
        *t++ = g_text[i];
    }
    TEST_ASSERT_TRUE_MESSAGE(pack(text, t - text, NULL, area, sizeof(area)), g_err);
    TEST_ASSERT_EQUAL_MEMORY(g_area, area, sizeof(area));
    free(text);
}

/* a small file with a hash: this one was made with another program */
#define SMALL "LXA-LOOK 1\nsource x\n"
#define SMALL_HASH "2eb41760"

void test_hash(void)
{
    static const char dos[] = "\xef\xbb\xbfLXA-LOOK 1\r\nsource x\r\nend " SMALL_HASH "\r\n";

    TEST_ASSERT_TRUE_MESSAGE(pack(SMALL "end " SMALL_HASH "\n", strlen(SMALL) + 13, g_area, NULL, LXA_LOOK_SIZE), g_err);
    TEST_ASSERT_TRUE_MESSAGE(pack(dos, sizeof(dos) - 1, g_area, NULL, LXA_LOOK_SIZE), g_err);
    refused("LXA-LOOK 1\nsource y\nend " SMALL_HASH "\n", 3, "hash");
    refused(SMALL "end 1234567\n", 3, "not understood");
    refused(SMALL "end 123456789\n", 3, "not understood");
    refused(SMALL "end 0x123456\n", 3, "not understood");
}

void test_end(void)
{
    char *text = changed("\nend", "\nend", "\n");

    refused(text, line_of(text, text + strlen(text)) - 1, "cut off");
    free(text);
    refused_change("\nend", "end", "end\nmore", 1, "behind the end");
}

void test_no_look_file(void)
{
    refused("", 1, "no look file");
    refused("\n", 1, "no look file");
    refused("LXA-LOOK 2\nend\n", 1, "version");
    refused("LXA-LOOK 1\nsource \x80\nend\n", 2, "not ASCII");
    TEST_ASSERT_FALSE(pack("LXA-LOOK 1\n\0\nend\n", 17, NULL, NULL, LXA_LOOK_SIZE));
    TEST_ASSERT_TRUE_MESSAGE(!strncmp("line 2: ", g_err, 8), g_err);
}

void test_pictures(void)
{
    refused_change("glyph 65 ", "\n", "\n.", 1, "characters instead of 8");
    refused_change("glyph 65 ", "\n.", "\n", 1, "characters instead of 8");
    refused_change("glyph 65 ", "\n.", "\nx", 1, "'x'");
    refused_change("glyph 66 ", "glyph", "########\nglyph", 0, "more than 8 rows");
    refused_change("glyph 66 ", "glyph", ".......#\nglyph", 0, "more than 8 rows");
    refused_change("shape CYCLE", "\nshape", "\n###########\nshape", 1, "more than 9 rows");
    refused_change("image DEPTH med normal", "\nS", "\nX", 1, "'X'");
    refused_change("image DEPTH med normal", "\nS", "\n", 1, "characters instead of 24");
    refused_change("image DEPTH med selected", "image", "SSSS\nimage", 0, "SSSS");
    refused_change("pointer BUSY", "\n0", "\n4", 1, "'4'");
    /* the end of the file within a picture */
    refused("LXA-LOOK 1\npointer BUSY 16 offset 0,0\n0000000000000000\n", 3, "the file ends");
}

void test_names_and_values(void)
{
    refused_change("image", "DEPTH", "DEEP", 0, "no image DEEP");
    refused_change("image", "med", "medium", 0, "no size medium");
    refused_change("image", "normal", "usual", 0, "no state usual");
    refused_change("image", "24x11", "25x11", 0, "24x11");
    refused_change("image", "box 24x11", "box 65x11", 0, "64x64");
    refused_change("menu", "box 13x8", "box 13x65", 0, "64x64");
    refused_change("image", "box 24x11", "box 0x11", 0, "1x1");
    refused_change("image", "at -1,0", "at -2,0", 0, "stands out");
    refused_change("image", "at -1,0", "at 2,0", 0, "stands out");
    refused_change("image DEPTH med selected", "at -1,0", "at 0,0", 0, "same place");
    refused_change("same normal", "same normal", "same inactiv", 0, "no state inactiv");
    refused_change("image DEPTH med normal", "\n", " same disabled\n", 0, "must come before");
    refused_change("menu", "MENUCHECK", "DEPTH", 0, "no menu image");
    refused_change("rows", "DEPTH", "SIZE", 0, "stretched");
    refused_change("rows", "med", "hi", 0, "med or low");
    refused_change("rows DEPTH med 8:", " 10", " 11", 0, "rows 0 to 10");
    refused_change("rows DEPTH med 8:", " 10", "", 0, "7 rows instead of 8");
    refused_change("rows DEPTH med 8:", " 10", " 10 10", 0, "more than 8");
    refused_change("rows DEPTH med 8:", "8:", "99:", 0, "height 99");
    refused_change("rows DEPTH med 8:", "0 2", "00001", 0, "not understood");
    refused_change("rows DEPTH med 8:", " 10", " 10x", 0, "not understood");
    refused_change("shape", "CYCLE", "ROUND", 0, "no shape ROUND");
    refused_change("shape", "repeat 4", "repeat 9", 0, "0 to 8");
    refused_change("shape", "11x9", "11x65", 0, "11x9");
    refused_change("shape", "26x13", "26x11", 0, "26x13");
    refused_change("pointer", "DEFAULT", "HAND", 0, "no pointer HAND");
    refused_change("pointer", "16", "17", 0, "16 rows");
    refused_change("pointer", "-1,0", "-17,0", 0, "offset");
    refused_change("font", "8x8", "8x9", 0, "3.1");
    refused_change("font", "font 8", "font 10", 0, "no font 10");
    refused_change("font", "baseline 6", "baseline 7", 0, "3.1");
    refused_change("font", "flags 65", "flags many", 0, "not understood");
    refused_change("glyph", "32", "31", 0, "no glyph 31");
    refused_change("glyph", "32", "256", 0, "no glyph 256");
    refused_change("glyph", "loc 0 8", "loc 0 9", 0, "1 to 8");
    refused_change("glyph", "loc 0 8", "loc 0 0", 0, "1 to 8");
    refused_change("glyph", "loc 0 8", "loc -1 8", 0, "1 to 8");
    refused_change("glyph", "loc 0 8", "loc 0", 0, "not understood");
    refused_change("glyph", "loc 0 8", "loc 9999 8", 0, "at most");
    refused_change("glyph 34", "loc 16", "loc 8", 8, "overlaps");
    refused_change("source", "source", "sauce", 0, "sauce");
    refused_change("source", "source", "glyph 65\nsource", 0, "follow a font");
}

void test_twice(void)
{
    refused_change("source", "\n", "\nsource y\n", 1, "twice");
    refused_change("font 9", "font 9 10x9", "font 8 8x8", 0, "twice");
    refused_change("glyph 33", "33", "32", 0, "twice");
    refused_change("image DEPTH med disabled", "disabled", "normal", 0, "twice");
    refused_change("menu MENUCHECK 14x9", "14x9 at 0,0 box 14x9", "13x8 at 0,0 box 13x8", 0, "twice");
    refused_change("rows DEPTH med 9", "9: 0", "8:", 0, "twice");
    refused_change("shape CHECK", "CHECK26X13 26x13", "CYCLE 11x9 repeat 6", 0, "twice");
    refused_change("pointer BUSY", "BUSY", "DEFAULT", 0, "twice");
}

/* without the lines from the one that begins with from to the one before to */
static char *without(const char *from, const char *to)
{
    const char *a = strstr(g_text, from), *b;
    char *out = malloc(g_len + 1);

    need(a != NULL, from);
    b = strstr(a + 1, to);
    need(b != NULL, to);
    sprintf(out, "%.*s%s", (int)(a - g_text), g_text, b);
    return out;
}

static void incomplete(const char *from, const char *to, const char *line, const char *reason)
{
    char *text = without(from, to), *at = strstr(text, line);

    need(at != NULL, line);
    refused(text, line_of(text, at) + (*at == '\n'), reason);
    free(text);
}

void test_missing_parts(void)
{
    /* in a part, its line */
    incomplete("glyph 65 ", "glyph 66 ", "font 8", "no glyph 65");
    incomplete("glyph default", "\nfont 9", "font 8", "no glyph default");
    incomplete("image ZOOM low inactive", "image ZOOM low disabled", "image ZOOM low normal", "no state inactive");
    /* a whole part, the last line */
    incomplete("font 9", "image", "\nend", "font 9 is missing");
    incomplete("image MX low-two normal", "image DEPTH hi-two", "\nend", "image MX low-two is missing");
    incomplete("menu AMIGAKEY", "rows", "\nend", "menu AMIGAKEY is missing");
    incomplete("shape CYCLE", "shape CHECK", "\nend", "shape CYCLE is missing");
    incomplete("pointer BUSY", "end", "\nend", "pointer BUSY is missing");
}

/* a font without loc: one glyph behind the other, equal ones at one place */
void test_glyphs_without_loc(void)
{
    char *text = malloc(1 << 20), *t = text;
    uint8_t area[LXA_LOOK_SIZE];
    size_t loc = u16(g_area, FIELD(Look, font[0]) + FIELD(LookFont, loc)), size;
    int g, y;

    t += sprintf(t, "LXA-LOOK 1\nfont 8 8x8 baseline 6 style 0 flags 65 boldsmear 1 pri 10\n");
    for (g = 32; g < 256; g++)
    {
        t += sprintf(t, "glyph %d\n", g);
        for (y = 0; y < 8; y++)     /* glyph 255 looks like glyph 254 */
            t += sprintf(t, "%s\n", (g == 255 ? 254 : g) >> y & 1 ? "#......." : ".......#");
    }
    t += sprintf(t, "glyph default\n");
    for (y = 0; y < 8; y++)
        t += sprintf(t, "########\n");
    sprintf(t, "end\n");
    TEST_ASSERT_TRUE_MESSAGE(pack(text, strlen(text), g_area, area, sizeof(area)), g_err);
    TEST_ASSERT_EQUAL_INT(224, u16(area, FIELD(Look, font[0]) + FIELD(LookFont, modulo)));
    TEST_ASSERT_EQUAL_INT(0, u16(area, loc));
    TEST_ASSERT_EQUAL_INT(8, u16(area, loc + 4));
    TEST_ASSERT_EQUAL_INT(222 * 8, u16(area, loc + 4 * 222));
    TEST_ASSERT_EQUAL_INT(222 * 8, u16(area, loc + 4 * 223));
    TEST_ASSERT_EQUAL_INT(223 * 8, u16(area, loc + 4 * 224));
    /* the other font's addresses are the same */
    for (size = 0; size < sizeof(struct LookFont); size++)
        TEST_ASSERT_EQUAL_INT(g_area[FIELD(Look, font[1]) + size], area[FIELD(Look, font[1]) + size]);
    free(text);
}

/* what a file leaves out comes from the base */
void test_base(void)
{
    static const char some[] =
        "LXA-LOOK 1\n"
        "image SIZE med normal 18x10 at 0,0 box 2x1\nTT\n"
        "image SIZE med selected 18x10 at 0,0 box 2x1\nKK\n"
        "image SIZE med inactive 18x10 at 0,0 box 2x1 same normal\n"
        "image SIZE med disabled 18x10 at 0,0 box 2x1 same selected\n"
        "menu MENUCHECK 13x8 at 1,1 box 1x1\nT\n"
        "menu MENUCHECK 60x50 at 1,1 box 1x1\nL\n"
        "shape CHECK26X13 26x13\n"
        "..........................\n..........................\n..........................\n"
        "..........................\n..........................\n..........................\n"
        "..........................\n..........................\n..........................\n"
        "..........................\n..........................\n..........................\n"
        ".........................#\n"
        "end\n";
    /* where these parts begin in default.look, and what follows them */
    static const char *const replaced[][2] = {
        { "image SIZE med normal", "image CLOSE med normal" },
        { "menu MENUCHECK 13x8", "menu MENUCHECK 14x9" }, { "shape CHECK26X13", "pointer" },
    };
    uint8_t area[LXA_LOOK_SIZE], again[LXA_LOOK_SIZE];
    char *text = strdup(g_text), *whole = malloc(g_len + sizeof(some));
    size_t i;

    /* the same as one file that has everything */
    for (i = 0; i < 3; i++)
    {
        char *from = strstr(text, replaced[i][0]), *to = strstr(from, replaced[i][1]);

        memmove(from, to, strlen(to) + 1);
    }
    *strstr(text, "\nend") = 0;
    sprintf(whole, "%s\n%s", text, strchr(some, '\n') + 1);
    free(text);
    text = whole;
    TEST_ASSERT_TRUE_MESSAGE(pack(some, strlen(some), g_area, area, sizeof(area)), g_err);
    compare(text, area);
    TEST_ASSERT_TRUE_MESSAGE(pack(text, strlen(text), NULL, again, sizeof(again)), g_err);
    compare(text, again);
    TEST_ASSERT_EQUAL_INT(48 + 1, u16(area, FIELD(Look, menu_count)));
    free(text);

    /* into the base itself */
    memcpy(again, g_area, sizeof(again));
    TEST_ASSERT_TRUE(look_pack(some, strlen(some), again, again, sizeof(again), g_err, sizeof(g_err)));
    TEST_ASSERT_EQUAL_MEMORY(area, again, sizeof(area));

    /* nothing in the file, and everything */
    TEST_ASSERT_TRUE(pack("LXA-LOOK 1\nend\n", 15, g_area, area, sizeof(area)));
    compare(g_text, area);
    TEST_ASSERT_TRUE(pack(g_text, g_len, area, again, sizeof(again)));
    TEST_ASSERT_EQUAL_MEMORY(g_area, again, sizeof(again));

    /* no area as base */
    memset(area, 0, sizeof(area));
    TEST_ASSERT_FALSE(pack(some, strlen(some), area, NULL, LXA_LOOK_SIZE));
}

/* a line that begins with # is a comment, but for a glyph's or shape's row too many */
void test_comments(void)
{
    static const char *const comments[][3] = {      /* behind the picture of what, and what follows it */
        { "glyph default", "######## eight\n", "\n\n" }, { "glyph default", "#######\n#########\n", "\n\n" },
        { "glyph default", "#.\n# x\n", "\n\n" }, { "shape CYCLE", "########### eleven\n#\n", "\nshape" },
        { "image DEPTH med inactive", "########################\n", "\nimage" },
        { "menu MENUCHECK 13x8", "#############\n", "\nmenu" },
        { "pointer DEFAULT", "################\n", "\npointer" },
    };
    uint8_t area[LXA_LOOK_SIZE];
    size_t i;

    for (i = 0; i < sizeof(comments) / sizeof(comments[0]); i++)
    {
        const char *old = comments[i][2];
        char new[64], *text;

        snprintf(new, sizeof(new), "\n%s%s", comments[i][1], old + 1);
        text = changed(comments[i][0], old, new);
        TEST_ASSERT_TRUE_MESSAGE(pack(text, strlen(text), NULL, area, sizeof(area)), g_err);
        TEST_ASSERT_EQUAL_MEMORY(g_area, area, sizeof(area));
        free(text);
    }
}

/* the end of a text without a line end, right behind a picture */
void test_ends_behind_a_picture(void)
{
    refused("LXA-LOOK 1\nmenu MENUCHECK 13x8 at 0,0 box 1x1\nT\n#", 4, "cut off");
    refused("LXA-LOOK 1\nfont 8 8x8 baseline 6 style 0 flags 65 boldsmear 1 pri 10\nglyph 32\n"
            "########\n########\n########\n########\n########\n########\n########\n########\n#", 12, "cut off");
}

/* what an older AmigaOS may have otherwise in its fonts is read, not used */
void test_font_values(void)
{
    char *text = changed("font 8", "style 0 flags 65 boldsmear 1 pri 10", "style 1 flags 97 boldsmear 2 pri -5");
    uint8_t area[LXA_LOOK_SIZE];

    TEST_ASSERT_TRUE_MESSAGE(pack(text, strlen(text), NULL, area, sizeof(area)), g_err);
    TEST_ASSERT_EQUAL_MEMORY(g_area, area, sizeof(area));
    free(text);
}

/* an image of the kind that is stretched, all states alike */
static char *stretched_image(char *t, const char *name, const char *size, int width)
{
    int y;

    t += sprintf(t, "image %s %s normal %dx11 at 0,0 box 1x11\n", name, size, width);
    for (y = 0; y < 11; y++)
        t += sprintf(t, "T\n");
    for (y = 1; y < 4; y++)
        t += sprintf(t, "image %s %s %s %dx11 at 0,0 box 1x11 same normal\n", name, size,
                     y == 1 ? "selected" : y == 2 ? "inactive" : "disabled", width);
    return t;
}

/* The ROM stretches images of 11 rows that begin at the top, so these must be so. */
void test_stretched_images_are_whole(void)
{
    char text[2000];

    refused_change("image DEPTH med normal", "at -1,0 box 24x11", "at -1,0 box 24x10", 0, "as high");
    refused_change("image SDEPTH low-two normal", "at 0,0 box 17x11", "at 0,1 box 17x11", 0, "as high");
    /* the old look is not stretched */
    strcpy(stretched_image(text + sprintf(text, "LXA-LOOK 1\n"), "ZOOM", "med-old", 24), "end\n");
    TEST_ASSERT_TRUE_MESSAGE(pack(text, strlen(text), g_area, NULL, LXA_LOOK_SIZE), g_err);
}

enum { MED, LOW, HI, OLD = 16, TWO = 32 };

/* packs an image DEPTH of each of the sizes in given with the rows of a file;
 * those have the file's rows then, the other ones what they had */
static void check_rows(const int *given, int n, const char *rows)
{
    static const int all[] = { MED, LOW, HI, MED | TWO, LOW | TWO, HI | TWO };
    static const char *const sizes[] = { "med", "low", "hi" };
    static const uint8_t new[] = { 0, 0, 0, 0, 0, 0, 0, 10 };
    uint8_t area[LXA_LOOK_SIZE];
    char text[8000], *t = text;
    int i, k, h;

    t += sprintf(t, "LXA-LOOK 1\n%s", rows);     /* the order does not matter */
    for (i = 0; i < n; i++)
    {
        char size[16];

        sprintf(size, "%s%s", sizes[given[i] & 3], given[i] & TWO ? "-two" : "");
        t = stretched_image(t, "DEPTH", size, (given[i] & 3) == LOW ? 18 : 24);
    }
    strcpy(t, "end\n");
    TEST_ASSERT_TRUE_MESSAGE(pack(text, strlen(text), g_area, area, sizeof(area)), g_err);
    for (k = 0; k < 6; k++)
    {
        for (i = 0; i < n && given[i] != all[k]; i++)
            ;
        for (h = 3; h <= 64; h++)
        {
            const uint8_t *got = look_unpack_rows(area, 0, all[k], h), *was = look_unpack_rows(g_area, 0, all[k], h);
            char what[80];

            sprintf(what, "size %d height %d of a file with size %d", all[k], h, given[0]);
            if (i < n)
                was = *rows && h == 8 ? new : NULL;
            TEST_ASSERT_TRUE_MESSAGE(!got == !was && (!got || !memcmp(got, was, h)), what);
        }
        TEST_ASSERT_TRUE(look_unpack_rows(area, 1, all[k], 8) != NULL);     /* ZOOM */
    }
}

void test_rows_belong_to_the_images_of_the_file(void)
{
    static const int hi[] = { HI }, med_two[] = { MED | TWO }, med[] = { MED }, low_two[] = { LOW | TWO },
                     group[] = { MED, HI, MED | TWO, HI | TWO };
    static const char med_rows[] = "rows DEPTH med 8: 0 0 0 0 0 0 0 10\n";
    static const char low_rows[] = "rows DEPTH low 8: 0 0 0 0 0 0 0 10\n";
    char text[4000];

    /* default.look: each image has the rows of its group */
    TEST_ASSERT_TRUE(look_unpack_rows(g_area, 0, HI | TWO, 20) != NULL);
    TEST_ASSERT_TRUE(look_unpack_rows(g_area, 0, LOW | TWO, 20) != NULL);
    check_rows(hi, 1, "");
    check_rows(hi, 1, med_rows);
    check_rows(med_two, 1, "");
    check_rows(med_two, 1, med_rows);
    check_rows(med, 1, "");
    check_rows(med, 1, med_rows);
    check_rows(low_two, 1, "");
    check_rows(low_two, 1, low_rows);
    check_rows(group, 4, med_rows);

    /* rows for no image of the file */
    sprintf(text, "LXA-LOOK 1\n%send\n", med_rows);
    TEST_ASSERT_FALSE(pack(text, strlen(text), g_area, NULL, LXA_LOOK_SIZE));
    TEST_ASSERT_TRUE_MESSAGE(!strncmp("line 2: ", g_err, 8), g_err);
    sprintf(text, "LXA-LOOK 1\n%s", med_rows);
    strcpy(stretched_image(stretched_image(text + strlen(text), "DEPTH", "low", 18), "DEPTH", "med-old", 24), "end\n");
    TEST_ASSERT_FALSE(pack(text, strlen(text), g_area, NULL, LXA_LOOK_SIZE));
    TEST_ASSERT_TRUE_MESSAGE(!strncmp("line 2: ", g_err, 8), g_err);
}

/* n menu images of 1 pixel, in sizes that default.look does not have */
static char *small_menus(char *t, int n)
{
    for (; n > 0; n--)
        t += sprintf(t, "menu AMIGAKEY %dx%d at 0,0 box 1x1\nT\n", 1 + n % 16, 20 + n / 16);
    return t;
}

void test_limit_of_menu_images(void)
{
    char *text = malloc(100000);

    strcpy(small_menus(text + sprintf(text, "LXA-LOOK 1\n"), 256), "end\n");
    TEST_ASSERT_FALSE(pack(text, strlen(text), g_area, NULL, LXA_LOOK_SIZE));
    TEST_ASSERT_TRUE_MESSAGE(!strncmp("line 512: more than 255", g_err, 23), g_err);
    /* with the 48 of the base */
    strcpy(small_menus(text + sprintf(text, "LXA-LOOK 1\n"), 255 - 48), "end\n");
    TEST_ASSERT_TRUE_MESSAGE(pack(text, strlen(text), g_area, NULL, LXA_LOOK_SIZE), g_err);
    strcpy(small_menus(text + sprintf(text, "LXA-LOOK 1\n"), 256 - 48), "end\n");
    TEST_ASSERT_FALSE(pack(text, strlen(text), g_area, NULL, LXA_LOOK_SIZE));
    TEST_ASSERT_TRUE_MESSAGE(strstr(g_err, "more than 255") != NULL, g_err);
    free(text);
}

void test_limit_of_columns(void)
{
#define FONT "LXA-LOOK 1\nfont 8 8x8 baseline 6 style 0 flags 65 boldsmear 1 pri 10\n"
#define FULL "########\n########\n########\n########\n########\n########\n########\n########\n"
#define EMPTY "........\n........\n........\n........\n........\n........\n........\n........\n"
#define FONT9 "LXA-LOOK 1\nfont 9 10x9 baseline 6 style 0 flags 65 boldsmear 1 pri 0\n"
#define DOTS FULL "########\n"
    /* topaz 8 fits into its room, so that topaz 9 is at the same address in every look */
    refused(FONT "glyph 32 loc 1801 8\n" FULL "end\n", 3, "at most 1808");
    refused(FONT "glyph 32 loc 1800 8\n" FULL "end\n", 2, "no glyph 33");
    refused(FONT "glyph 32 loc 1800 8\n" FULL "glyph 33\n" EMPTY "end\n", 20, "too wide together");
    refused(FONT9 "glyph 32 loc 4089 8\n" DOTS "end\n", 3, "at most 4096");
    refused(FONT9 "glyph 32 loc 4088 8\n" DOTS "end\n", 2, "no glyph 33");
}

/* pictures of 4096 runs each: 15 fit into the pool of 65535 bytes, the 16th does not */
void test_limit_of_the_pool(void)
{
    char *text = malloc(100000), *t = text;
    unsigned random = 1;
    int i, k, role = 1;

    t += sprintf(t, "LXA-LOOK 1\n");
    for (i = 0; i < 16; i++)
    {
        t += sprintf(t, "menu %s %dx%d at -1,-1 box 64x64\n", i < 9 ? "MENUCHECK" : "AMIGAKEY", 62 + i % 3,
                     62 + i / 3 % 3);
        for (k = 0; k < 64 * 64; k++)
        {
            random = random * 1103515245 + 12345;
            role = (role + 1 + (random >> 16) % 7) % 8;     /* another one than before */
            *t++ = "-BSDFKLT"[role];
            if (k % 64 == 63)
                *t++ = '\n';
        }
    }
    strcpy(t, "end\n");
    refused(text, 1 + 16 * 65, "too large together");
    free(text);
}

/* a base that is damaged, as in a ROM file that is: refused, or something is
 * packed, but nothing outside of it is read */
void test_damaged_base(void)
{
    static const char none[] = "LXA-LOOK 1\nend\n";
    int used = u16(g_area, FIELD(Look, used)), cut, at;
    uint8_t base[LXA_LOOK_SIZE];

    /* everything behind `used` is outside */
    for (cut = used - 1; cut > (int)sizeof(struct Look); cut -= 397)
    {
        memcpy(base, g_area, sizeof(base));
        base[FIELD(Look, used)] = cut >> 8;
        base[FIELD(Look, used) + 1] = cut;
        TEST_ASSERT_FALSE(pack(none, strlen(none), base, NULL, LXA_LOOK_SIZE));
        TEST_ASSERT_TRUE_MESSAGE(strstr(g_err, "damaged") != NULL, g_err);
    }
    /* a table without entries */
    for (cut = 0; cut < 2; cut++)
    {
        memcpy(base, g_area, sizeof(base));
        memset(base + (cut ? FIELD(Look, menu_count) : FIELD(Look, image_count)), 0, 2);
        TEST_ASSERT_FALSE(pack(none, strlen(none), base, NULL, LXA_LOOK_SIZE));
        TEST_ASSERT_TRUE_MESSAGE(strstr(g_err, "damaged") != NULL, g_err);
    }
    for (at = 16; at < used; at += at < (int)sizeof(struct Look) ? 1 : 13)
        for (cut = 0; cut < 2; cut++)
        {
            memcpy(base, g_area, sizeof(base));
            base[at] = cut ? 0xff : 0;
            pack(none, strlen(none), base, NULL, LXA_LOOK_SIZE);
        }
}

void test_too_much_for_the_area(void)
{
    unsigned used = u16(g_area, FIELD(Look, used));
    int last = line_of(g_text, strstr(g_text, "\nend")) + 1;
    char expected[32];

    TEST_ASSERT_TRUE_MESSAGE(pack(g_text, g_len, NULL, NULL, used), g_err);
    TEST_ASSERT_FALSE(pack(g_text, g_len, NULL, NULL, used - 1));
    snprintf(expected, sizeof(expected), "line %d: ", last);
    TEST_ASSERT_TRUE_MESSAGE(!strncmp(expected, g_err, strlen(expected)), g_err);
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr(g_err, "too large"), g_err);
    TEST_ASSERT_FALSE(pack(g_text, g_len, NULL, NULL, 1));
}

void test_cut_off_anywhere(void)
{
    size_t len;

    for (len = 0; len < g_len - 4; len += 97)
    {
        TEST_ASSERT_FALSE(pack(g_text, len, NULL, NULL, LXA_LOOK_SIZE));
        TEST_ASSERT_TRUE_MESSAGE(!strncmp("line ", g_err, 5), g_err);
    }
}

/* any byte changed: refused or not, but nothing else happens */
void test_damaged_anywhere(void)
{
    static const char bytes[] = "9-#x \n";
    size_t at, i = 0;

    for (at = 0; at < g_len; at += 211)
    {
        char was = g_text[at];

        g_text[at] = bytes[i++ % (sizeof(bytes) - 1)];
        pack(g_text, g_len, i & 1 ? g_area : NULL, NULL, LXA_LOOK_SIZE);
        g_text[at] = was;
    }
}

void test_err_may_be_short_or_missing(void)
{
    char err[6] = "";
    uint8_t area[1];

    TEST_ASSERT_FALSE(look_pack("", 0, NULL, area, 1, err, sizeof(err)));
    TEST_ASSERT_EQUAL_STRING("line ", err);
    TEST_ASSERT_FALSE(look_pack("", 0, NULL, area, 1, NULL, 0));
}

void test_find_area(void)
{
    size_t romsize = 3 * LXA_LOOK_SIZE, size = 0;
    uint8_t *rom = calloc(1, romsize);

    TEST_ASSERT_TRUE(!look_find_area(rom, romsize, &size));
    TEST_ASSERT_TRUE(!look_find_area(rom, 0, &size));
    memcpy(rom + 2 * LXA_LOOK_SIZE, g_area, LXA_LOOK_SIZE);
    TEST_ASSERT_TRUE(look_find_area(rom, romsize, &size) == rom + 2 * LXA_LOOK_SIZE);
    TEST_ASSERT_EQUAL_INT(LXA_LOOK_SIZE, size);
    /* longer than the ROM */
    TEST_ASSERT_TRUE(!look_find_area(rom, romsize - 1, &size));
    TEST_ASSERT_TRUE(!look_find_area(rom, 2 * LXA_LOOK_SIZE + 16, &size));
    /* twice */
    memcpy(rom + 100, LXA_LOOK_MARK, LXA_LOOK_MARK_SIZE);
    TEST_ASSERT_TRUE(!look_find_area(rom, romsize, &size));
    free(rom);
}

/* look_install() of a file with these bytes (NULL: of what is there) into a ROM with
 * lxa's own look; the ROM is as it was unless that works, and only its area changes */
static bool install(const char *path, const char *bytes, size_t len, uint8_t *area)
{
    size_t romsize = 2 * LXA_LOOK_SIZE, i;
    uint8_t *rom = calloc(1, romsize), *at = rom + LXA_LOOK_SIZE / 2;
    bool ok;

    if (bytes)
    {
        FILE *f = fopen(path, "wb");

        need(f && fwrite(bytes, 1, len, f) == len && !fclose(f), path);
    }
    memcpy(at, g_area, LXA_LOOK_SIZE);
    g_err[0] = 0;
    alarm(20);                          /* it must not wait for anything */
    ok = look_install(rom, romsize, path, g_err, sizeof(g_err));
    alarm(0);
    need(!ok || area, "installed");
    if (ok)
        memcpy(area, at, LXA_LOOK_SIZE);
    else
        TEST_ASSERT_EQUAL_MEMORY(g_area, at, LXA_LOOK_SIZE);
    for (i = 0; i < romsize; i++)
        TEST_ASSERT_TRUE(!rom[i] || (rom + i >= at && rom + i < at + LXA_LOOK_SIZE));
    free(rom);
    return ok;
}

/* installing text does what packing it with the ROM's look does, and says what is missing */
static void installed(const char *path, const char *text, const char *missing)
{
    static uint8_t area[LXA_LOOK_SIZE], packed[LXA_LOOK_SIZE];

    TEST_ASSERT_TRUE_MESSAGE(install(path, text, strlen(text), area), g_err);
    TEST_ASSERT_EQUAL_STRING(missing, g_err);
    TEST_ASSERT_TRUE_MESSAGE(pack(text, strlen(text), g_area, packed, sizeof(packed)), g_err);
    TEST_ASSERT_TRUE_MESSAGE(!memcmp(packed, area, sizeof(area)), missing);
    TEST_ASSERT_EQUAL_INT_MESSAGE(48, u16(area, FIELD(Look, menu_count)), missing);
}

static void installed_without(const char *path, const char *from, const char *to, const char *missing)
{
    char *text = without(from, to);

    installed(path, text, missing);
    free(text);
}

/* what a file leaves out can be used, comes from the ROM's look, and is told */
void test_install_tells_what_is_missing(void)
{
    char dir[] = "/tmp/test-look-XXXXXX", path[64], from[64], to[8], missing[80], *line;
    int menus = 0, rows = 0;

    need(mkdtemp(dir), "mkdtemp");
    snprintf(path, sizeof(path), "%s/x.look", dir);
    installed(path, g_text, "");
    installed(path, "LXA-LOOK 1\nend\n", "font 8 is missing");
    installed_without(path, "font 9", "image", "font 9 is missing");
    installed_without(path, "image MX low-two normal", "image DEPTH hi-two", "image MX low-two is missing");
    installed_without(path, "menu AMIGAKEY", "rows", "menu AMIGAKEY is missing");
    installed_without(path, "shape CYCLE", "shape CHECK", "shape CYCLE is missing");
    installed_without(path, "pointer BUSY", "end", "pointer BUSY is missing");
    /* each size of the menus' images, and each height of the stretched ones */
    for (line = strstr(g_text, "\nmenu "); line; line = strstr(line + 1, "\nmenu "), menus++)
    {
        int n = strstr(line, " at ") - (line + 1);
        const char *next = strstr(line + 1, "\nmenu ");

        snprintf(from, sizeof(from), "%.*s at ", n, line + 1);
        snprintf(to, sizeof(to), "%.5s", next ? next + 1 : strstr(line, "\n\n") + 2);
        snprintf(missing, sizeof(missing), "%.*s is missing", n, line + 1);
        installed_without(path, from, to, missing);
    }
    TEST_ASSERT_EQUAL_INT(48, menus);
    for (line = strstr(g_text, "\nrows "); line; line = strstr(line + 1, "\nrows "), rows++)
    {
        snprintf(from, sizeof(from), "%.*s", (int)strcspn(line + 1, ":") + 1, line + 1);
        snprintf(missing, sizeof(missing), "%.*s is missing", (int)strcspn(line + 1, ":"), line + 1);
        installed_without(path, from, line[1 + strcspn(line + 1, "\n") + 1] == 'r' ? "rows " : "\n", missing);
    }
    TEST_ASSERT_EQUAL_INT(96, rows);
    installed_without(path, "menu MENUCHECK 14x9", "menu AMIGAKEY 21x9", "menu MENUCHECK 14x9 is missing");
    installed_without(path, "rows DEPTH", "\nshape", "rows DEPTH med 8 is missing");
    unlink(path);
    rmdir(dir);
}

static void not_installed(const char *path, const char *bytes, size_t len, const char *reason)
{
    TEST_ASSERT_FALSE_MESSAGE(install(path, bytes, len, NULL), reason);
    TEST_ASSERT_TRUE_MESSAGE(strstr(g_err, reason) == g_err, g_err);
    TEST_ASSERT_TRUE(!strpbrk(g_err, "\n\r\t\033"));
}

void test_install(void)
{
    static const char arrow[] = "LXA-LOOK 1\nimage MX med normal 17x9 at 0,0 box 1x1\nS\n"
        "image MX med selected 17x9 at 0,0 box 1x1 same normal\nimage MX med inactive 17x9 at 0,0 box 1x1 same normal\n"
        "image MX med disabled 17x9 at 0,0 box 1x1 same normal\nend\n";
    static const char none[] = "LXA-LOOK 1\nend\n";
    static const char tab[] = "LXA-LOOK 1\nmenu MENUCHECK 13x8 at 0,0 box 2x1\nT\t\nend\n";
    char dir[] = "/tmp/test-look-XXXXXX", path[64], *large = malloc((1 << 20) + 1);
    uint8_t area[LXA_LOOK_SIZE], packed[LXA_LOOK_SIZE], rom[64] = { 0 };

    need(mkdtemp(dir) != NULL, dir);
    snprintf(path, sizeof(path), "%s/a.look", dir);
    TEST_ASSERT_TRUE_MESSAGE(install(path, g_text, g_len, area), g_err);
    TEST_ASSERT_EQUAL_MEMORY(g_area, area, sizeof(area));
    /* the rest comes from the look that is there */
    TEST_ASSERT_TRUE_MESSAGE(install(path, arrow, sizeof(arrow) - 1, area), g_err);
    TEST_ASSERT_TRUE(pack(arrow, sizeof(arrow) - 1, g_area, packed, sizeof(packed)));
    TEST_ASSERT_EQUAL_MEMORY(packed, area, sizeof(area));
    TEST_ASSERT_TRUE(memcmp(g_area, area, sizeof(area)) != 0);
    TEST_ASSERT_FALSE(look_install(rom, sizeof(rom), path, g_err, sizeof(g_err)));
    TEST_ASSERT_EQUAL_STRING("this lxa.rom has no place for a look", g_err);
    TEST_ASSERT_FALSE(look_install(rom, sizeof(rom), path, NULL, 0));

    not_installed(path, "", 0, "line 1: this is no look file");
    not_installed(path, "\x7f" "ELF\0\1", 6, "line 1: this is no look file");
    not_installed(path, g_text, g_len / 2, "line ");
    /* a character that the reason quotes */
    not_installed(path, tab, sizeof(tab) - 1, "line 3: row 1 of the picture has a '?'");

    /* the limit, with a comment that fills the file */
    memset(large, '#', (1 << 20) + 1);
    memcpy(large, "LXA-LOOK 1\n", 11);
    memcpy(large + (1 << 20) - 5, "\nend\n", 5);
    TEST_ASSERT_TRUE_MESSAGE(install(path, large, 1 << 20, area), g_err);
    TEST_ASSERT_TRUE(pack(none, sizeof(none) - 1, g_area, packed, sizeof(packed)));
    TEST_ASSERT_EQUAL_MEMORY(packed, area, sizeof(area));
    memcpy(large + (1 << 20) - 5, "#\nend\n", 6);
    not_installed(path, large, (1 << 20) + 1, "it is larger than 1 MB");
    unlink(path);

    not_installed(path, NULL, 0, "No such file or directory");
    not_installed(dir, NULL, 0, "it is a directory");
    need(!mkfifo(path, 0600), path);
    not_installed(path, NULL, 0, "it is no regular file");
    unlink(path);
    need(!symlink("/dev/zero", path), path);
    not_installed(path, NULL, 0, "it is no regular file");
    unlink(path);
    rmdir(dir);
    free(large);
}

void test_rom_has_the_own_look(void)
{
    size_t romsize, size;
    uint8_t *rom, *area;

    if (!g_rom_path)
    {
        TEST_IGNORE_MESSAGE("no lxa.rom was built");
        return;
    }
    rom = (uint8_t *)read_file(g_rom_path, &romsize);
    area = look_find_area(rom, romsize, &size);
    need(area != NULL, "no area in lxa.rom, or more than one");
    TEST_ASSERT_EQUAL_INT(0, (area - rom) % 4);
    TEST_ASSERT_EQUAL_INT(LXA_LOOK_SIZE, size);
    TEST_ASSERT_EQUAL_MEMORY(g_area, area, size);
    free(rom);
}

static void test_own_look_can_be_packed(void)
{
    g_text = read_file(g_look_path, &g_len);
    TEST_ASSERT_TRUE_MESSAGE(pack(g_text, g_len, NULL, g_area, sizeof(g_area)), g_err);
}

int main(int argc, char **argv)
{
    int failures;

    if (argc < 2)
        return 2;
    g_look_path = argv[1];
    g_rom_path = argc > 2 ? argv[2] : NULL;
    UNITY_BEGIN();
    RUN_TEST(test_own_look_can_be_packed);
    if (Unity.TestFailures)
        return UNITY_END();
    RUN_TEST(test_everything_comes_back);
    RUN_TEST(test_area);
    RUN_TEST(test_line_ends_and_utf8_mark);
    RUN_TEST(test_hash);
    RUN_TEST(test_end);
    RUN_TEST(test_no_look_file);
    RUN_TEST(test_pictures);
    RUN_TEST(test_names_and_values);
    RUN_TEST(test_twice);
    RUN_TEST(test_missing_parts);
    RUN_TEST(test_glyphs_without_loc);
    RUN_TEST(test_base);
    RUN_TEST(test_comments);
    RUN_TEST(test_ends_behind_a_picture);
    RUN_TEST(test_font_values);
    RUN_TEST(test_stretched_images_are_whole);
    RUN_TEST(test_rows_belong_to_the_images_of_the_file);
    RUN_TEST(test_limit_of_menu_images);
    RUN_TEST(test_limit_of_columns);
    RUN_TEST(test_limit_of_the_pool);
    RUN_TEST(test_damaged_base);
    RUN_TEST(test_too_much_for_the_area);
    RUN_TEST(test_cut_off_anywhere);
    RUN_TEST(test_damaged_anywhere);
    RUN_TEST(test_err_may_be_short_or_missing);
    RUN_TEST(test_find_area);
    RUN_TEST(test_install);
    RUN_TEST(test_install_tells_what_is_missing);
    RUN_TEST(test_rom_has_the_own_look);
    failures = UNITY_END();
    free(g_text);
    return failures;
}
