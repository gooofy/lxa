#include "unity.h"

#include "screen_view.h"

/* graphics/view.h */
#define LACE        0x0004
#define SUPERHIRES  0x0020
#define HIRES       0x8000
#define SPRITES     0x4000

void setUp(void)
{
}

void tearDown(void)
{
}

static void check_picture(int w, int h, uint16_t modes, bool rtg, int pw, int ph)
{
    int px, py;

    screen_view_pixel_size(modes, rtg, &px, &py);
    TEST_ASSERT_EQUAL_INT(pw, w * px);
    TEST_ASSERT_EQUAL_INT(ph, h * py);
}

void test_proportions_follow_the_mode(void)
{
    check_picture(640, 256, HIRES | SPRITES, false, 640, 512);
    check_picture(320, 256, SPRITES, false, 640, 512);
    check_picture(640, 512, HIRES | LACE, false, 640, 512);
    check_picture(320, 512, LACE, false, 640, 512);
    check_picture(1280, 256, HIRES | SUPERHIRES, false, 1280, 1024);
    check_picture(1280, 512, HIRES | SUPERHIRES | LACE, false, 1280, 1024);
    check_picture(640, 200, HIRES, false, 640, 400);
    /* the mode counts, not the size: a 640 pixel wide lores screen */
    check_picture(640, 256, 0, false, 1280, 512);
    check_picture(800, 600, 0x5000, true, 800, 600);
    check_picture(640, 480, HIRES | LACE, true, 640, 480);
}

void test_start_scale(void)
{
    TEST_ASSERT_EQUAL_INT(2, screen_view_start_scale(640, 512, 1920, 1032));
    TEST_ASSERT_EQUAL_INT(2, screen_view_start_scale(640, 512, 1280, 1024));
    TEST_ASSERT_EQUAL_INT(1, screen_view_start_scale(640, 512, 1279, 1024));
    TEST_ASSERT_EQUAL_INT(1, screen_view_start_scale(640, 512, 1280, 1023));
    TEST_ASSERT_EQUAL_INT(4, screen_view_start_scale(640, 512, 3840, 2100));
    TEST_ASSERT_EQUAL_INT(1, screen_view_start_scale(1280, 1024, 1024, 700));
    TEST_ASSERT_EQUAL_INT(1, screen_view_start_scale(640, 512, 0, 0));
}

static void check_place(int pw, int ph, int ww, int wh, int x, int y, int w, int h)
{
    screen_view_rect_t r = screen_view_place(pw, ph, ww, wh);

    TEST_ASSERT_EQUAL_INT(x, r.x);
    TEST_ASSERT_EQUAL_INT(y, r.y);
    TEST_ASSERT_EQUAL_INT(w, r.w);
    TEST_ASSERT_EQUAL_INT(h, r.h);
}

void test_picture_keeps_its_proportions(void)
{
    check_place(640, 512, 640, 512, 0, 0, 640, 512);
    check_place(640, 512, 1280, 1024, 0, 0, 1280, 1024);
    check_place(640, 512, 1920, 1024, 320, 0, 1280, 1024);
    check_place(640, 512, 640, 1000, 0, 244, 640, 512);
    check_place(640, 512, 1000, 800, 0, 0, 1000, 800);
    check_place(640, 512, 900, 512, 130, 0, 640, 512);
    check_place(640, 512, 320, 400, 0, 72, 320, 256);
    check_place(640, 512, 1, 1, 0, 0, 1, 1);
}

/* every host pixel of the picture is in the Amiga pixel drawn there: the one
 * that covers its centre */
void test_pointer_in_every_size(void)
{
    static const int sizes[][2] = {{640, 512}, {1280, 1024}, {1000, 700}, {1264, 1384}, {333, 777}, {1920, 1080}};

    for (unsigned s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++)
    {
        screen_view_rect_t r = screen_view_place(640, 512, sizes[s][0], sizes[s][1]);
        int last = -1, x, y;

        for (int hx = r.x; hx < r.x + r.w; hx++)
        {
            double centre = (hx - r.x + 0.5) * 640 / r.w;

            screen_view_to_screen(&r, 640, 256, hx, r.y, &x, &y);
            TEST_ASSERT_EQUAL_INT((int)centre, x);
            TEST_ASSERT_EQUAL_INT(0, y);
            TEST_ASSERT_TRUE(x >= last);
            last = x;
        }
        TEST_ASSERT_EQUAL_INT(639, last);
        for (int hy = r.y; hy < r.y + r.h; hy++)
        {
            screen_view_to_screen(&r, 640, 256, r.x, hy, &x, &y);
            TEST_ASSERT_EQUAL_INT((int)((hy - r.y + 0.5) * 256 / r.h), y);
        }
        TEST_ASSERT_EQUAL_INT(255, y);
    }
}

void test_pointer_beside_the_picture_is_at_its_edge(void)
{
    screen_view_rect_t r = screen_view_place(640, 512, 1920, 1080);
    int x, y;

    screen_view_to_screen(&r, 640, 256, 0, 0, &x, &y);
    TEST_ASSERT_EQUAL_INT(0, x);
    TEST_ASSERT_EQUAL_INT(0, y);
    screen_view_to_screen(&r, 640, 256, 1919, 1079, &x, &y);
    TEST_ASSERT_EQUAL_INT(639, x);
    TEST_ASSERT_EQUAL_INT(255, y);
    screen_view_to_screen(&r, 640, 256, r.x - 1, r.y + r.h, &x, &y);
    TEST_ASSERT_EQUAL_INT(0, x);
    TEST_ASSERT_EQUAL_INT(255, y);
    screen_view_to_screen(&r, 640, 256, -500, -500, &x, &y);
    TEST_ASSERT_EQUAL_INT(0, x);
    TEST_ASSERT_EQUAL_INT(0, y);
}

void test_smooth_scale(void)
{
    screen_view_rect_t r;

    /* whole multiples need none */
    r = screen_view_place(640, 512, 640, 512);
    TEST_ASSERT_EQUAL_INT(0, screen_view_smooth_scale(640, 512, &r));
    r = screen_view_place(640, 512, 2000, 1024);
    TEST_ASSERT_EQUAL_INT(0, screen_view_smooth_scale(640, 512, &r));
    /* others: the next one above, to be made smaller */
    r = screen_view_place(640, 512, 616, 768);
    TEST_ASSERT_EQUAL_INT(1, screen_view_smooth_scale(640, 512, &r));
    r = screen_view_place(640, 512, 641, 900);
    TEST_ASSERT_EQUAL_INT(2, screen_view_smooth_scale(640, 512, &r));
    r = screen_view_place(640, 512, 1248, 768);
    TEST_ASSERT_EQUAL_INT(2, screen_view_smooth_scale(640, 512, &r));
    r = screen_view_place(640, 512, 1290, 2000);
    TEST_ASSERT_EQUAL_INT(3, screen_view_smooth_scale(640, 512, &r));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_proportions_follow_the_mode);
    RUN_TEST(test_start_scale);
    RUN_TEST(test_picture_keeps_its_proportions);
    RUN_TEST(test_pointer_in_every_size);
    RUN_TEST(test_pointer_beside_the_picture_is_at_its_edge);
    RUN_TEST(test_smooth_scale);
    return UNITY_END();
}
