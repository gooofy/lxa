/*
 * lxa_ftxt.c - text between the Amiga's clipboard, IFF FTXT in ISO 8859-1,
 * and the host's, UTF-8 (Phase 261).
 *
 * Characters ISO 8859-1 does not have get an ASCII form where there is an
 * obvious one (replacements[]) and are `?` otherwise, as is every byte that
 * is no valid UTF-8.  Line ends are LF on both sides; CR LF from the host
 * becomes LF.
 */

#include "lxa_ftxt.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define HEADER 20       /* FORM size FTXT CHRS size */

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (24 - 8 * i));
}

char *ftxt_to_utf8(const uint8_t *clip, size_t size)
{
    char *text, *t;
    size_t end;

    if (size < 12 || memcmp(clip, "FORM", 4) != 0 || memcmp(clip + 8, "FTXT", 4) != 0)
        return NULL;
    end = (size_t)get32(clip + 4) + 8;
    if (end > size)
        end = size;
    t = text = malloc(2 * size + 1);
    if (!text)
        return NULL;
    for (size_t at = 12; at + 8 <= end;)
    {
        size_t length = get32(clip + at + 4), left = end - at - 8;
        const uint8_t *data = clip + at + 8;
        bool chrs = memcmp(clip + at, "CHRS", 4) == 0;

        if (length > left)
            length = left;
        for (size_t i = 0; chrs && i < length; i++)
        {
            if (data[i] >= 0x80)
            {
                *t++ = (char)(0xc0 | data[i] >> 6);
                *t++ = (char)(0x80 | (data[i] & 0x3f));
            }
            else if (data[i])       /* the host's text ends at a 0 */
                *t++ = (char)data[i];
        }
        at += 8 + length + (length & 1);
    }
    *t = 0;
    if (t == text)
    {
        free(text);
        return NULL;
    }
    return text;
}

/* No form is longer than the character is in UTF-8: the text never grows. */
static const struct
{
    uint16_t first, last;
    const char *form;
} replacements[] = {
    {0x0152, 0x0152, "OE"}, {0x0153, 0x0153, "oe"},
    {0x2000, 0x200a, " "},                              /* spaces */
    {0x200b, 0x200d, ""},                               /* no width */
    {0x2010, 0x2015, "-"},                              /* hyphens and dashes */
    {0x2018, 0x201b, "'"}, {0x201c, 0x201f, "\""},
    {0x2022, 0x2022, "*"},                              /* bullet */
    {0x2026, 0x2026, "..."},
    {0x2028, 0x2029, "\n"},
    {0x202f, 0x202f, " "},
    {0x2032, 0x2032, "'"}, {0x2033, 0x2033, "\""},      /* minutes, seconds */
    {0x2039, 0x2039, "<"}, {0x203a, 0x203a, ">"},
    {0x205f, 0x205f, " "}, {0x2060, 0x2060, ""},
    {0x20ac, 0x20ac, "EUR"},
    {0x2122, 0x2122, "TM"},
    {0x2212, 0x2212, "-"},                              /* minus */
    {0xfeff, 0xfeff, ""},                               /* byte order mark */
};

static const char *replacement(uint32_t c)
{
    for (size_t i = 0; i < sizeof(replacements) / sizeof(replacements[0]); i++)
        if (c >= replacements[i].first && c <= replacements[i].last)
            return replacements[i].form;
    return "?";
}

/* The character at *s, which moves behind it; 0xffff for a byte that begins
 * none.  The text ends with a 0, which continues no character. */
static uint32_t next_char(const uint8_t **s)
{
    static const uint32_t least[] = {0, 0x80, 0x800, 0x10000};
    const uint8_t *p = *s;
    int more = *p < 0x80 ? 0 : *p >= 0xc2 && *p < 0xe0 ? 1 : (*p & 0xf0) == 0xe0 ? 2 : *p >= 0xf0 && *p < 0xf5 ? 3 : -1;
    uint32_t c;

    ++*s;
    if (more <= 0)
        return more ? 0xffff : *p;
    c = *p & (0x3f >> more);
    for (int i = 1; i <= more; i++)
    {
        if ((p[i] & 0xc0) != 0x80)
            return 0xffff;
        c = c << 6 | (p[i] & 0x3f);
    }
    if (c < least[more] || c > 0x10ffff || (c >= 0xd800 && c < 0xe000))
        return 0xffff;
    *s += more;
    return c;
}

uint8_t *ftxt_from_utf8(const char *text, size_t most, size_t *size)
{
    const uint8_t *s = (const uint8_t *)text;
    size_t length = strlen(text), n = 0;
    uint8_t *clip, *t;

    *size = 0;
    if (!length)
        return NULL;
    if (length > most)          /* it may still fit */
        length = most;
    clip = malloc(HEADER + length + 4);     /* the longest form, the pad byte */
    if (!clip)
        return NULL;
    t = clip + HEADER;
    while (*s && HEADER + n <= most)
    {
        uint32_t c = next_char(&s);

        if (c == '\r' && *s == '\n')
            continue;
        if (c < 0x100)
            t[n++] = (uint8_t)c;
        else
            for (const char *form = replacement(c); *form; form++)
                t[n++] = (uint8_t)*form;
    }
    if (n & 1)
        t[n] = 0;
    *size = n ? HEADER + n + (n & 1) : 0;
    if (!n || *size > most)
    {
        free(clip);
        return NULL;
    }
    memcpy(clip, "FORM....FTXTCHRS....", HEADER);
    put32(clip + 4, (uint32_t)(*size - 8));
    put32(clip + 16, (uint32_t)n);
    return clip;
}
