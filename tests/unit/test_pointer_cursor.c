/*
 * Unit tests for pointer_cursor.c: an Amiga pointer as a cursor of the host
 */

#include "unity.h"
#include "pointer_cursor.h"

#include <stdlib.h>
#include <string.h>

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
    TEST_ASSERT_TRUE(pointer_cursor_make(&p, x, y, &c));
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

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_whole_multiples);
    RUN_TEST(test_hot_spot);
    RUN_TEST(test_between_two_sizes);
    RUN_TEST(test_smaller_than_the_pointer);
    RUN_TEST(test_nothing_to_see);
    return UNITY_END();
}
