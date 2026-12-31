/*
 * Unit tests for pointer_cursor.c: an Amiga pointer as a cursor of the host
 */

#include "unity.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* what pointer_cursor.c asks for */
static size_t g_bytes;
static int g_calls;

static void *counted_calloc(size_t n, size_t size)
{
    g_calls++;
    g_bytes += n * size;
    return calloc(n, size);
}

#define calloc counted_calloc
#include "pointer_cursor.c"
#undef calloc

#define LIMIT 512               /* as doc/configuration.md says */

#define RED   0xffff0000u
#define GREEN 0xff00ff00u

static lxa_pointer_t p;
static pointer_cursor_t c;

void setUp(void)
{
    memset(&p, 0, sizeof(p));
    memset(&c, 0, sizeof(c));
    p.width = 16;
    p.height = 16;
    p.pixel_width = 2;              /* on a hires screen */
    p.pixel_height = 1;
    p.colors[1] = 0xff0000;
    p.colors[2] = 0x00ff00;
}

void tearDown(void)
{
    free(c.pixels);
}

static void set(int x, int y, int pen)
{
    p.pixels[y * p.width + x] = (uint8_t)pen;
}

static uint32_t at(int x, int y)
{
    return c.pixels[y * c.w + x];
}

static void make(double x, double y, int w, int h, int hot_x, int hot_y)
{
    free(c.pixels);
    TEST_ASSERT_TRUE(pointer_cursor_make(&p, x, y, 0, &c));
    TEST_ASSERT_EQUAL_INT(w, c.w);
    TEST_ASSERT_EQUAL_INT(h, c.h);
    TEST_ASSERT_EQUAL_INT(hot_x, c.hot_x);
    TEST_ASSERT_EQUAL_INT(hot_y, c.hot_y);
}

/* sharp, and without the empty border */
void test_whole_multiples(void)
{
    set(0, 0, 1);
    set(1, 1, 2);
    make(1, 2, 4, 4, 0, 1);         /* 640x256 shown as 640x512 */
    TEST_ASSERT_EQUAL_HEX32(RED, at(0, 0));
    TEST_ASSERT_EQUAL_HEX32(RED, at(1, 1));
    TEST_ASSERT_EQUAL_HEX32(0, at(2, 1));
    TEST_ASSERT_EQUAL_HEX32(GREEN, at(2, 2));
    TEST_ASSERT_EQUAL_HEX32(GREEN, at(3, 3));
    make(3, 6, 12, 12, 1, 3);
    for (int y = 0; y < 12; y++)
        for (int x = 0; x < 12; x++)
            TEST_ASSERT_EQUAL_HEX32(x < 6 && y < 6 ? RED : x >= 6 && y >= 6 ? GREEN : 0, at(x, y));
}

/* the hot spot is where the Amiga has it, also outside of the picture */
void test_hot_spot(void)
{
    set(0, 0, 1);
    p.left = -16;
    p.top = -8;
    make(1, 2, 17, 18, 16, 17);
    p.left = 10;
    p.top = 5;
    make(1, 2, 12, 11, 0, 0);
    TEST_ASSERT_EQUAL_HEX32(0, at(0, 0));
    TEST_ASSERT_EQUAL_HEX32(RED, at(10, 9));    /* the hot spot is the lower half of its pixel */
    TEST_ASSERT_EQUAL_HEX32(RED, at(11, 10));
}

/* the size is right on average, the edges are partly transparent, the color is no darker */
void test_between_two_sizes(void)
{
    double area = 0;

    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            set(x, y, 1);
    make(1.25, 2.5, 40, 40, 0, 1);
    TEST_ASSERT_EQUAL_HEX32(RED, at(20, 20));
    p.width = 5;
    p.height = 5;
    memset(p.pixels, 1, 25);
    make(1.25, 2.5, 13, 13, 0, 1);
    for (int y = 0; y < c.h; y++)
        for (int x = 0; x < c.w; x++)
        {
            if (at(x, y))
                TEST_ASSERT_EQUAL_HEX32(0xff0000, at(x, y) & 0xffffff);
            area += (at(x, y) >> 24) / 255.0;
        }
    TEST_ASSERT_DOUBLE_WITHIN(0.5, 12.5 * 12.5, area);
    TEST_ASSERT_EQUAL_HEX32(0x80, at(12, 5) >> 24);
}

void test_smaller_than_the_pointer(void)
{
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            set(x, y, x & 1 ? 1 : 2);
    make(0.25, 0.5, 8, 8, 0, 0);
    TEST_ASSERT_EQUAL_HEX32(0xff808000, at(3, 3));
}

void test_nothing_to_see(void)
{
    make(1, 2, 1, 1, 0, 0);
    TEST_ASSERT_EQUAL_HEX32(0, at(0, 0));
    p.width = p.height = 0;
    make(1, 2, 1, 1, 0, 0);
}

static void solid(int w, int h)
{
    memset(&p.pixels, 0, sizeof(p.pixels));
    p.width = w;
    p.height = h;
    memset(p.pixels, 1, (size_t)w * (size_t)h);
}

static int clamp(double v, int from, int to)
{
    return v < from ? from : v > to ? to : (int)v;
}

/* one call, within the limits: where it is seen, from the hot spot, by the arithmetic of
 * the Amiga's screen, and what it costs */
static void check_place(double sx, double sy)
{
    double left = round(p.left * sx) - floor(sx / 2), top = round(p.top * sy) - floor(sy / 2);
    int x0 = clamp(floor(left), 1 - LIMIT, LIMIT), x1 = clamp(ceil(left + p.width * p.pixel_width * sx), 1 - LIMIT, LIMIT);
    int y0 = clamp(floor(top), 1 - LIMIT, LIMIT), y1 = clamp(ceil(top + p.height * p.pixel_height * sy), 1 - LIMIT, LIMIT);
    int bx0 = LIMIT, by0 = LIMIT, bx1 = -LIMIT, by1 = -LIMIT;
    char what[120];

    snprintf(what, sizeof(what), "%dx%d at %d,%d, scale %g,%g", p.width, p.height, p.left, p.top, sx, sy);
    free(c.pixels);
    g_calls = 0;
    g_bytes = 0;
    TEST_ASSERT_TRUE_MESSAGE(pointer_cursor_make(&p, sx, sy, 0, &c), what);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, g_calls, what);
    TEST_ASSERT_EQUAL_INT_MESSAGE((size_t)c.w * (size_t)c.h * 4, g_bytes, what);
    TEST_ASSERT_TRUE_MESSAGE(c.w >= 1 && c.w <= LIMIT && c.h >= 1 && c.h <= LIMIT, what);
    TEST_ASSERT_TRUE_MESSAGE(c.hot_x >= 0 && c.hot_x < c.w && c.hot_y >= 0 && c.hot_y < c.h, what);
    if (x0 >= x1 || y0 >= y1)
    {
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, c.w * c.h, what);
        TEST_ASSERT_EQUAL_HEX32_MESSAGE(0, at(0, 0), what);
        return;
    }
    for (int y = 0; y < c.h; y++)
        for (int x = 0; x < c.w; x++)
            if (at(x, y))
            {
                bx0 = x < bx0 ? x : bx0;
                bx1 = x + 1 > bx1 ? x + 1 : bx1;
                by0 = y < by0 ? y : by0;
                by1 = y + 1 > by1 ? y + 1 : by1;
            }
    TEST_ASSERT_EQUAL_INT_MESSAGE(x0, bx0 - c.hot_x, what);
    TEST_ASSERT_EQUAL_INT_MESSAGE(x1, bx1 - c.hot_x, what);
    TEST_ASSERT_EQUAL_INT_MESSAGE(y0, by0 - c.hot_y, what);
    TEST_ASSERT_EQUAL_INT_MESSAGE(y1, by1 - c.hot_y, what);
}

/* An image that fits keeps its size and its place, whatever the offset; what is too far
 * from the hot spot is cut off. */
void test_far_offsets(void)
{
    static const int far[] = { 0, 5, -5, 128, -128, 240, -240, 300, -300, 505, -505, 4000, -4000, 32767, -32768 };
    static const double scale[] = { 1, 2, 1.25, 8 };
    const int n = sizeof(far) / sizeof(*far);

    for (int tall = 0; tall < 2; tall++)
    {
        solid(tall ? 16 : 8, tall ? 60 : 8);
        for (int i = 0; i < n; i++)
            for (int k = 0; k < 4; k++)
                for (int which = 1; which < 4; which++)
                {
                    p.left = which & 1 ? far[i] : -3;
                    p.top = which & 2 ? far[i] : -3;
                    check_place(scale[k], scale[k]);
                    check_place(scale[k], 1);
                }
    }
}

/* the part that is left is the right one */
void test_cut_in_the_middle(void)
{
    solid(16, 16);
    memset(p.pixels, 2, 16 * 8);    /* the upper half; the lower one is red */
    p.left = -8;
    p.top = -520;
    make(1, 1, 32, 512, 8, 511);
    TEST_ASSERT_EQUAL_HEX32(RED, at(0, 0));     /* its row 9 */
    TEST_ASSERT_EQUAL_HEX32(RED, at(31, 6));
    TEST_ASSERT_EQUAL_HEX32(0, at(0, 7));
    p.top = 504;
    make(1, 1, 32, 512, 8, 0);
    TEST_ASSERT_EQUAL_HEX32(0, at(0, 503));
    TEST_ASSERT_EQUAL_HEX32(GREEN, at(0, 504));
    TEST_ASSERT_EQUAL_HEX32(GREEN, at(31, 511));
}

/* only an image that is itself too large is made smaller, before anything is allocated */
void test_too_large(void)
{
    static const int far[] = { 0, -100, -255, 4000, -4000, 32767, -32768 };

    solid(16, 255);
    p.left = -8;
    p.top = -127;
    for (int i = 0; i < 7; i++)
    {
        p.top = far[i];
        g_calls = 0;
        g_bytes = 0;
        free(c.pixels);
        TEST_ASSERT_TRUE(pointer_cursor_make(&p, 8, 8, 0, &c));
        TEST_ASSERT_EQUAL_INT(1, g_calls);
        TEST_ASSERT_EQUAL_INT((size_t)c.w * (size_t)c.h * 4, g_bytes);
        TEST_ASSERT_TRUE(c.w <= LIMIT && c.h <= LIMIT);
        if (far[i] <= 0 && far[i] >= -255)
        {
            /* all of it, as large as can be, and the hot spot at the same part of it */
            TEST_ASSERT_INT_WITHIN(2, LIMIT - 1, c.h);
            TEST_ASSERT_INT_WITHIN(1, 32 * (LIMIT - 1) / 255, c.w);
            TEST_ASSERT_INT_WITHIN(2, -far[i] * (LIMIT - 1) / 255, c.hot_y);
        }
    }
    solid(16, 64);                  /* just fits: 16 * 2 * 8 = 256, 64 * 8 = 512 */
    p.left = p.top = 0;
    make(8, 8, 256, 512, 4, 4);

    /* 171 rows are 512.0 pixels, but they begin within one: the last is cut off */
    solid(16, 172);
    memset(p.pixels, 0, 16);
    p.top = -1;
    make(1, 2.994152, 32, 512, 0, 2);
    TEST_ASSERT_EQUAL_HEX32(RED, at(0, 511));
    solid(172, 16);
    for (int y = 0; y < 16; y++)
        set(0, y, 0);
    p.pixel_width = 1;
    p.left = -1;
    p.top = 0;
    make(2.994152, 1, 512, 16, 2, 0);
    TEST_ASSERT_EQUAL_HEX32(RED, at(511, 0));
}

/* the host refuses: the same picture at half the size, and soon no more */
void test_refused(void)
{
    int n;

    solid(16, 16);
    p.left = -200;
    p.top = -200;
    for (n = 0; n < 100; n++)
    {
        free(c.pixels);
        if (!pointer_cursor_make(&p, 2, 2, n, &c))
            break;
        TEST_ASSERT_TRUE(c.w <= LIMIT >> n && c.h <= LIMIT >> n);
        TEST_ASSERT_INT_WITHIN(2, 401 >> n, c.w);
    }
    TEST_ASSERT_TRUE(!c.pixels);
    TEST_ASSERT_EQUAL_INT(7, n);    /* 512, 256, ... 8 */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_whole_multiples);
    RUN_TEST(test_hot_spot);
    RUN_TEST(test_between_two_sizes);
    RUN_TEST(test_smaller_than_the_pointer);
    RUN_TEST(test_nothing_to_see);
    RUN_TEST(test_far_offsets);
    RUN_TEST(test_cut_in_the_middle);
    RUN_TEST(test_too_large);
    RUN_TEST(test_refused);
    return UNITY_END();
}
