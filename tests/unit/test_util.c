#include "unity.h"

#include <stdbool.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "util.h"

extern FILE *g_logf;
extern bool g_debug;

static char g_log_path[256];

static void *write_char_log_line(void *arg)
{
    const char *text = (const char *)arg;

    while (*text)
    {
        lputc(LOG_INFO, *text++);
    }

    return NULL;
}

static void assert_log_contains_exactly_once(const char *needle)
{
    FILE *file = fopen(g_log_path, "r");
    TEST_ASSERT_NOT_NULL(file);

    char buffer[4096];
    size_t bytes_read = fread(buffer, 1, sizeof(buffer) - 1, file);
    fclose(file);
    buffer[bytes_read] = '\0';

    const char *first = strstr(buffer, needle);
    TEST_ASSERT_NOT_NULL(first);
    TEST_ASSERT_TRUE(strstr(first + 1, needle) == NULL);
}

void setUp(void)
{
    snprintf(g_log_path, sizeof(g_log_path), "/tmp/lxa_test_util_%d.log", (int)getpid());
    unlink(g_log_path);

    g_logf = fopen(g_log_path, "w+");
    TEST_ASSERT_NOT_NULL(g_logf);
    g_debug = false;
}

void tearDown(void)
{
    if (g_logf != NULL)
    {
        fclose(g_logf);
        g_logf = NULL;
    }

    unlink(g_log_path);
    g_debug = false;
}

void test_lputc_serializes_whole_lines_across_threads(void)
{
    pthread_t thread_a;
    pthread_t thread_b;
    static const char line_a[] = "AAAAAA\n";
    static const char line_b[] = "BBBBBB\n";

    TEST_ASSERT_EQUAL_INT(0, pthread_create(&thread_a, NULL, write_char_log_line, (void *)line_a));
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&thread_b, NULL, write_char_log_line, (void *)line_b));

    TEST_ASSERT_EQUAL_INT(0, pthread_join(thread_a, NULL));
    TEST_ASSERT_EQUAL_INT(0, pthread_join(thread_b, NULL));

    fflush(g_logf);

    assert_log_contains_exactly_once(line_a);
    assert_log_contains_exactly_once(line_b);
}

/* blocks of 512 bytes, at most 2 GB, and never a negative number of bytes */
static void check_disk(uint64_t blocks, uint64_t avail, uint64_t unit, uint32_t want_blocks, uint32_t want_used)
{
    uint32_t got_blocks = 0, got_used = 0;

    disk_blocks(blocks, avail, unit, &got_blocks, &got_used);
    TEST_ASSERT_EQUAL_UINT32(want_blocks, got_blocks);
    TEST_ASSERT_EQUAL_UINT32(want_used, got_used);
    TEST_ASSERT_TRUE(got_used <= got_blocks);
    TEST_ASSERT_TRUE((uint64_t)got_blocks * 512 <= INT32_MAX);
}

void test_disk_blocks(void)
{
    const uint32_t most = 4194303;      /* INT32_MAX / 512 */

    check_disk(0, 0, 4096, 0, 0);
    /* small ones are as they are */
    check_disk(1440, 1440, 1024, 2880, 0);
    check_disk(1440, 100, 1024, 2880, 2680);
    check_disk(1440, 0, 1024, 2880, 2880);
    check_disk(3, 1, 4096, 24, 16);
    /* about 2 GB */
    check_disk(524287, 524287, 4096, 4194296, 0);
    check_disk(524288, 524288, 4096, most, 0);
    /* large: much room, 1 GB, one block, nothing */
    check_disk(250000000, 125000000, 4096, most, 0);
    check_disk(250000000, 262144, 4096, most, most - 2097152);
    check_disk(250000000, 1, 4096, most, most - 8);
    check_disk(250000000, 0, 4096, most, most);
    /* 8 EB, and a file system that says nonsense */
    check_disk((uint64_t)1 << 51, (uint64_t)1 << 50, 4096, most, 0);
    check_disk(100, 200, 512, 100, 0);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_disk_blocks);
    RUN_TEST(test_lputc_serializes_whole_lines_across_threads);
    return UNITY_END();
}
