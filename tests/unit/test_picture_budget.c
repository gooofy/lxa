/* The loop of lxa's frames with a slow X server, in simulated time. */
#include <stdio.h>

#include "unity.h"

#include "picture_budget.h"

#define SECONDS 200

static struct picture_budget b;
static uint32_t noise;
static uint64_t now;                    /* us */
static uint64_t due;                    /* the next frame */
static int first;                       /* window, as in display_refresh_all() */
static int pictures[8];                 /* of each window in the last second */
static int changes[SECONDS];       /* between all pictures and shared, in each second of the last run */

void setUp(void)
{
    picture_budget_start(&b);
    noise = 1;
    now = due = 1000000;
    first = 0;
}

void tearDown(void)
{
}

/* `percent` below to `percent` above */
static int about(int us, int percent)
{
    noise = noise * 1103515245 + 12345;
    return us + (int)((int64_t)us * percent * ((int)(noise >> 16 & 0x7fff) - 16384) / 16384 / 100);
}

/* a frame with one picture for each window, if there is time for it */
static void frame(int windows, int cost)
{
    uint64_t gap;
    int left_out = -1;

    if (now < due)
        now = due;
    due = now < due + BUDGET_FRAME_US ? due + BUDGET_FRAME_US : now + BUDGET_FRAME_US;
    now += 300;                         /* what lxa does besides */
    gap = now - b.frame_us;
    for (int n = 0; n < windows; n++)
    {
        int i = (first + n) % windows;

        if (picture_budget_allows(&b))
        {
            int us = about(cost, 10);

            now += us;
            picture_budget_picture(&b, us);
            pictures[i]++;
        }
        else if (left_out < 0)
            left_out = i;
    }
    if (left_out >= 0)
        first = left_out;
    picture_budget_frame(&b, now, windows, gap);
}

/* the fewest pictures of a window in a second, after the first `settle` seconds */
static int run(int windows, int cost, int seconds, int settle)
{
    int fewest = 1000;

    for (int s = 0; s < seconds; s++)
    {
        uint64_t end = now + 1000000;

        changes[s] = 0;
        for (int i = 0; i < windows; i++)
            pictures[i] = 0;
        while (now < end)
        {
            bool shared = b.shared;

            frame(windows, cost);
            changes[s] += b.shared != shared;
        }
        for (int i = 0; i < windows; i++)
            if (s >= settle && pictures[i] < fewest)
                fewest = pictures[i];
    }
    return fewest;
}

static void check_steady(int windows, int need)
{
    char what[80];
    int fewest = run(windows, need / windows, SECONDS, 0), most = 0;

    snprintf(what, sizeof(what), "%d windows, %d us", windows, need);
    TEST_ASSERT_TRUE_MESSAGE(fewest > 0, what);
    for (int from = 5; from + 30 <= SECONDS; from++)
    {
        int n = 0;

        for (int s = from; s < from + 30; s++)
            n += changes[s];
        if (n > most)
            most = n;
    }
    TEST_ASSERT_TRUE_MESSAGE(most <= 1, what);
}

void test_a_constant_load_does_not_swing(void)
{
    for (int windows = 1; windows <= 8; windows *= 2)
        for (int need = 15000; need <= 40000; need += need < 21000 ? 50 : 1000)
        {
            setUp();
            check_steady(windows, need);
        }
}

void test_all_pictures_while_there_is_time(void)
{
    TEST_ASSERT_GREATER_OR_EQUAL(49, run(2, 8500, 60, 0));
    TEST_ASSERT_FALSE(b.shared);
}

void test_half_of_the_time_when_there_is_none(void)
{
    int fewest = run(4, 5500, 60, 5);

    TEST_ASSERT_TRUE(b.shared);
    TEST_ASSERT_INT_WITHIN(2, 23, fewest);      /* 10 of 22 ms */
}

/* The pictures of four windows change between too long and just too long, so
 * that the budget changes, too. */
static void bad_times(void)
{
    setUp();
    for (int i = 0; i < 30; i++)
    {
        run(4, 5500, 5, 0);
        run(4, 4300, 5, 0);
    }
    run(4, 5500, 5, 0);
    TEST_ASSERT_TRUE(b.shared);
}

void test_all_pictures_come_back(void)
{
    bad_times();
    TEST_ASSERT_GREATER_OR_EQUAL(49, run(2, 5500, 10, 4));      /* two windows have closed */
    bad_times();
    TEST_ASSERT_GREATER_OR_EQUAL(49, run(4, 2000, 10, 4));      /* the server is faster */
    bad_times();
    TEST_ASSERT_GREATER_OR_EQUAL(49, run(4, 50, 10, 4));
    run(8, 25000, 20, 0);
    TEST_ASSERT_TRUE(b.shared);
    TEST_ASSERT_GREATER_OR_EQUAL(49, run(8, 50, 10, 4));
}

/* the first trouble may be the machine's */
void test_a_short_load_is_forgotten(void)
{
    run(2, 8300, 20, 0);
    run(2, 9800, 5, 0);
    TEST_ASSERT_TRUE(b.shared);
    TEST_ASSERT_GREATER_OR_EQUAL(49, run(2, 8300, 60, 4));
}

void test_a_busy_moment_changes_nothing(void)
{
    for (int i = 0; i < 20; i++)
    {
        run(2, 8500, 5, 0);
        run(2, 11000, 1, 0);
        TEST_ASSERT_FALSE(b.shared);
    }
}

void test_one_long_picture_changes_nothing(void)
{
    run(2, 8000, 5, 0);
    for (int i = 0; i < 20; i++)
    {
        frame(2, 200000);
        TEST_ASSERT_FALSE(b.shared);
        run(2, 8000, 2, 0);
        TEST_ASSERT_FALSE(b.shared);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_a_constant_load_does_not_swing);
    RUN_TEST(test_all_pictures_while_there_is_time);
    RUN_TEST(test_half_of_the_time_when_there_is_none);
    RUN_TEST(test_all_pictures_come_back);
    RUN_TEST(test_a_short_load_is_forgotten);
    RUN_TEST(test_a_busy_moment_changes_nothing);
    RUN_TEST(test_one_long_picture_changes_nothing);
    return UNITY_END();
}
