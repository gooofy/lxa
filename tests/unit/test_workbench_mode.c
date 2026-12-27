#include <stdlib.h>

#include "unity.h"

#include "config.h"
#include "lxa_rtg_host.h"
#include "workbench_mode.h"

static bool g_board;

/* lxa_rtg.c */
bool rtg_enabled(void)
{
    return g_board;
}

uint32_t rtg_mode_id(int width, int height)
{
    if (width == 800 && height == 600)
        return 0x50041000;
    return width == 640 && height == 512 ? 0x500a1000 : 0;
}

void setUp(void)
{
    config_reset();
    unsetenv("LXA_WORKBENCH");
    g_board = false;
}

void tearDown(void)
{
}

static void check(const char *text, bool board, uint32_t id, int width, int height, int depth)
{
    workbench_mode_t mode = {0, 0, 0, 0};

    TEST_ASSERT_EQUAL_INT_MESSAGE(WORKBENCH_MODE_OK, workbench_mode_parse(text, board, &mode), text);
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(id, mode.display_id, text);
    TEST_ASSERT_EQUAL_INT_MESSAGE(width, mode.width, text);
    TEST_ASSERT_EQUAL_INT_MESSAGE(height, mode.height, text);
    TEST_ASSERT_EQUAL_INT_MESSAGE(depth, mode.depth, text);
}

void test_modes(void)
{
    check("640x256", false, 0x29000, 640, 256, 3);
    check("640x256x4", false, 0x29000, 640, 256, 2);
    check("640x512", false, 0x29004, 640, 512, 3);
    check("640X512X2", false, 0x29004, 640, 512, 1);
    check("640x512x256", false, 0x29004, 640, 512, 8);
    check("640x512x16", true, 0x29004, 640, 512, 4);
    check("640x512", true, 0x29004, 640, 512, 3);
    /* the board's */
    check("640x512x256", true, 0x500a1000, 640, 512, 8);
    check("800x600", true, 0x50041000, 800, 600, 8);
    check("800x600x256", true, 0x50041000, 800, 600, 8);
    check("640x256x256", true, 0x29000, 640, 256, 8);
}

void test_nonsense(void)
{
    static const struct { const char *text; bool board; workbench_mode_result_t result; } cases[] = {
        {"", true, WORKBENCH_MODE_FORM},           {"big", true, WORKBENCH_MODE_FORM},
        {"640", true, WORKBENCH_MODE_FORM},        {"640x", true, WORKBENCH_MODE_FORM},
        {"640x512x", true, WORKBENCH_MODE_FORM},   {"640x512x8x", true, WORKBENCH_MODE_FORM},
        {"640x512 8", true, WORKBENCH_MODE_FORM},  {"-640x512", true, WORKBENCH_MODE_FORM},
        {"640x+512", true, WORKBENCH_MODE_FORM},   {" 640x512", true, WORKBENCH_MODE_FORM},
        {"4294967936x512", true, WORKBENCH_MODE_SIZE},
        {"640x512x4294967304", true, WORKBENCH_MODE_COLOURS},
        {"641x512", true, WORKBENCH_MODE_SIZE},    {"0x0", false, WORKBENCH_MODE_SIZE},
        {"800x600", false, WORKBENCH_MODE_NEEDS_BOARD},
        {"800x600x16", true, WORKBENCH_MODE_COLOURS},
        {"640x512x0", false, WORKBENCH_MODE_COLOURS}, {"640x512x1", false, WORKBENCH_MODE_COLOURS},
        {"640x512x5", false, WORKBENCH_MODE_COLOURS}, {"640x512x512", false, WORKBENCH_MODE_COLOURS},
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        workbench_mode_t mode = {1, 2, 3, 4};

        TEST_ASSERT_EQUAL_INT_MESSAGE(cases[i].result, workbench_mode_parse(cases[i].text, cases[i].board, &mode),
                                      cases[i].text);
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, mode.display_id, "changed");
    }
}

static void check_setup(workbench_mode_source_t source, int height, int depth)
{
    workbench_mode_t mode = {0, 0, 0, 0};

    workbench_mode_setup();
    TEST_ASSERT_EQUAL_INT(source, workbench_mode_get(&mode));
    TEST_ASSERT_EQUAL_INT(height, mode.height);
    TEST_ASSERT_EQUAL_INT(depth, mode.depth);
}

/* liblxa never calls the setup; this test has to be the first */
void test_without_setup_the_rom_decides(void)
{
    workbench_mode_t mode;

    TEST_ASSERT_EQUAL_INT(WORKBENCH_MODE_NONE, workbench_mode_get(&mode));
}

void test_precedence(void)
{
    check_setup(WORKBENCH_MODE_DEFAULT, 512, 3);
    setenv("LXA_WORKBENCH", "640x256x4", 1);
    check_setup(WORKBENCH_MODE_CHOSEN, 256, 2);
    config_set_workbench("640x512x16");
    check_setup(WORKBENCH_MODE_CHOSEN, 512, 4);
    config_set_workbench_option("640x256x8");
    check_setup(WORKBENCH_MODE_CHOSEN, 256, 3);
    /* what is wrong is passed over */
    config_set_workbench_option("tall");
    check_setup(WORKBENCH_MODE_CHOSEN, 512, 4);
    config_set_workbench("800x600");
    check_setup(WORKBENCH_MODE_CHOSEN, 256, 2);
    setenv("LXA_WORKBENCH", "", 1);
    check_setup(WORKBENCH_MODE_DEFAULT, 512, 3);
    g_board = true;
    check_setup(WORKBENCH_MODE_CHOSEN, 600, 8);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_without_setup_the_rom_decides);
    RUN_TEST(test_modes);
    RUN_TEST(test_nonsense);
    RUN_TEST(test_precedence);
    return UNITY_END();
}
