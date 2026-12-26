/*
 * Unit Tests for the text of the shared clipboard (lxa_ftxt.c, Phase 261)
 */

#include "unity.h"
#include <stdlib.h>
#include <string.h>

#include "lxa_ftxt.h"

void setUp(void) {}
void tearDown(void) {}

#define CLIP(s) (const uint8_t *)(s), sizeof(s) - 1

static void to_utf8(const char *expected, const uint8_t *clip, size_t size)
{
    /* a copy that ends where the clip does, for the address sanitizer */
    uint8_t *copy = malloc(size ? size : 1);
    char *text;

    memcpy(copy, clip, size);
    text = ftxt_to_utf8(copy, size);
    if (expected)
        TEST_ASSERT_EQUAL_STRING(expected, text);
    else
        TEST_ASSERT_NULL(text);
    free(text);
    free(copy);
}

static void from_utf8(const char *expected, const char *text)
{
    size_t size, n = strlen(expected);
    uint8_t *clip = ftxt_from_utf8(text, 1000, &size);

    TEST_ASSERT_NOT_NULL(clip);
    TEST_ASSERT_EQUAL_INT(20 + n + (n & 1), size);
    TEST_ASSERT_EQUAL_MEMORY("FORM", clip, 4);
    TEST_ASSERT_EQUAL_UINT8(size - 8, clip[7]);
    TEST_ASSERT_EQUAL_MEMORY("FTXTCHRS", clip + 8, 8);
    TEST_ASSERT_EQUAL_UINT8(n, clip[19]);
    TEST_ASSERT_EQUAL_MEMORY(expected, clip + 20, n);
    free(clip);
}

void test_amiga_text(void)
{
    to_utf8("Hello", CLIP("FORM\0\0\0\x12" "FTXTCHRS\0\0\0\5Hello\0"));
    to_utf8("\xc3\xa4\xc2\xa7\xc3\xbf\n", CLIP("FORM\0\0\0\x10" "FTXTCHRS\0\0\0\4\xe4\xa7\xff\n"));
    /* a 0 would end the host's text */
    to_utf8("ab", CLIP("FORM\0\0\0\x10" "FTXTCHRS\0\0\0\3a\0b\0"));
}

void test_all_chrs_chunks_and_no_others(void)
{
    to_utf8("one two", CLIP("FORM\0\0\0\x30" "FTXTFONS\0\0\0\3xyz\0" "CHRS\0\0\0\3one\0" "CHRS\0\0\0\4 two"));
}

void test_no_text(void)
{
    to_utf8(NULL, CLIP(""));
    to_utf8(NULL, CLIP("FORM"));
    to_utf8(NULL, CLIP("just some text, no IFF"));
    to_utf8(NULL, CLIP("FORM\0\0\0\x10" "ILBMCHRS\0\0\0\4text"));
    to_utf8(NULL, CLIP("FORM\0\0\0\4" "FTXT"));
    to_utf8(NULL, CLIP("FORM\0\0\0\x0c" "FTXTCHRS\0\0\0\0"));
    to_utf8(NULL, CLIP("FORM\0\0\0\4" "FTXTCHRS\0\0\0\4text"));      /* behind the end */
}

void test_sizes_that_lie(void)
{
    to_utf8("text", CLIP("FORM\xff\xff\xff\xff" "FTXTCHRS\xff\xff\xff\xfftext"));
    to_utf8("tex", CLIP("FORM\0\0\1\0" "FTXTCHRS\0\0\0\3tex"));     /* no pad byte */
    to_utf8("te", CLIP("FORM\0\0\0\x0e" "FTXTCHRS\0\0\0\4text"));
    to_utf8("a", CLIP("FORM\0\0\1\0" "FTXTCHRS\0\0\0\1a\0CHR"));
}

void test_host_text(void)
{
    from_utf8("Hello", "Hello");
    from_utf8("\xe4\xa7\xff", "\xc3\xa4\xc2\xa7\xc3\xbf");
    from_utf8("a\nb\n\nc\rd\r", "a\r\nb\n\r\nc\rd\r");
}

void test_characters_the_amiga_does_not_have(void)
{
    from_utf8("'a' \"b\"", "\u2018a\u2019 \u201cb\u201d");
    from_utf8("1-2 - 3...", "1\u20132 \u2014 3\u2026");
    from_utf8("5 EUR", "5 \u20ac");
    from_utf8("? ? ?", "\u0416 \u65e5 \U0001f600");
    from_utf8("text", "\ufefftext");
}

void test_invalid_utf8(void)
{
    from_utf8("a?b", "a\x80" "b");
    from_utf8("?a", "\xc3" "a");
    from_utf8("?", "\xc3");                     /* cut off */
    from_utf8("??", "\xe2\x82");
    from_utf8("???", "\xf0\x9f\x98");
    from_utf8("??", "\xc0\x80");                /* overlong */
    from_utf8("???", "\xe0\x80\xaf");
    from_utf8("???", "\xed\xa0\x80");           /* a surrogate */
    from_utf8("????", "\xf4\x90\x80\x80");      /* above U+10FFFF */
    from_utf8("??", "\xfe\xff");
}

void test_nothing_and_too_much(void)
{
    size_t size;
    char text[200];

    TEST_ASSERT_NULL(ftxt_from_utf8("", 1000, &size));
    TEST_ASSERT_EQUAL_INT(0, size);
    TEST_ASSERT_NULL(ftxt_from_utf8("\ufeff", 1000, &size));
    TEST_ASSERT_EQUAL_INT(0, size);

    for (int n = 70; n < 90; n++)
        for (int kind = 0; kind < 2; kind++)
        {
            size_t length = 0, amiga = kind ? 3 * (n / 3) : n;
            uint8_t *clip;

            if (kind)
                while (length < amiga)
                {
                    memcpy(text + length, "\u20ac", 3);
                    length += 3;
                }
            else
                memset(text, 'x', length = n);
            text[length] = 0;
            clip = ftxt_from_utf8(text, 100, &size);
            if (amiga <= 80)
                TEST_ASSERT_EQUAL_INT(20 + amiga + (amiga & 1), size);
            else
                TEST_ASSERT_TRUE(size != 0);
            TEST_ASSERT_EQUAL(amiga <= 80, clip != NULL);
            free(clip);
        }
    /* many bytes, but not on the Amiga */
    for (int i = 0; i < 60; i++)
        memcpy(text + 2 * i, "\xc3\xa4", 3);
    free(ftxt_from_utf8(text, 100, &size));
    TEST_ASSERT_EQUAL_INT(80, size);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_amiga_text);
    RUN_TEST(test_all_chrs_chunks_and_no_others);
    RUN_TEST(test_no_text);
    RUN_TEST(test_sizes_that_lie);
    RUN_TEST(test_host_text);
    RUN_TEST(test_characters_the_amiga_does_not_have);
    RUN_TEST(test_invalid_utf8);
    RUN_TEST(test_nothing_and_too_much);
    return UNITY_END();
}
