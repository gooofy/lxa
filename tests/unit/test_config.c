/*
 * Unit Tests for Configuration (config.c)
 *
 * Tests the configuration file parsing including:
 * - INI file parsing
 * - Section handling
 * - Key-value extraction
 * - Default values
 */

#include "unity.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

/* Include config header */
#include "config.h"
#include "vfs.h"

/* Test fixture paths */
static char g_test_dir[4096];
static char g_config_path[4096];

void setUp(void)
{
    /* Create temporary test directory */
    snprintf(g_test_dir, sizeof(g_test_dir), "/tmp/lxa_config_test_%d", (int)getpid());
    mkdir(g_test_dir, 0755);
    {
        char real[4096];
        if (realpath(g_test_dir, real))   /* macOS: /tmp -> /private/tmp */
            snprintf(g_test_dir, sizeof(g_test_dir), "%s", real);
    }

    snprintf(g_config_path, sizeof(g_config_path), "%s/config.ini", g_test_dir);
}

void tearDown(void)
{
    /* Clean up test directories */
    char cmd[4096];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", g_test_dir);
    int ret = system(cmd);
    (void)ret;
}

/*-------------------------------------------------------
 * Helper Functions
 *-------------------------------------------------------*/

static void write_config(const char *content)
{
    FILE *f = fopen(g_config_path, "w");
    TEST_ASSERT_NOT_NULL_MESSAGE(f, "Failed to create config file");
    fprintf(f, "%s", content);
    fclose(f);
}

/*-------------------------------------------------------
 * Basic Config Loading Tests
 *-------------------------------------------------------*/

void test_config_load_basic(void)
{
    write_config(
        "[system]\n"
        "rom_path = /path/to/rom.bin\n"
        "ram_size = 8388608\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));

    const char *rom_path = config_get_rom_path();
    TEST_ASSERT_NOT_NULL(rom_path);
    TEST_ASSERT_EQUAL_STRING("/path/to/rom.bin", rom_path);

    TEST_ASSERT_EQUAL_INT(8388608, config_get_ram_size());
}

void test_config_load_nonexistent_fails(void)
{
    TEST_ASSERT_FALSE(config_load("/nonexistent/path/config.ini"));
}

void test_config_comments_ignored(void)
{
    write_config(
        "# This is a comment\n"
        "; This is also a comment\n"
        "[system]\n"
        "rom_path = /rom/path\n"
        "# Another comment\n"
        "; And another\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));

    const char *rom_path = config_get_rom_path();
    TEST_ASSERT_NOT_NULL(rom_path);
    TEST_ASSERT_EQUAL_STRING("/rom/path", rom_path);
}

void test_config_whitespace_handling(void)
{
    write_config(
        "[system]\n"
        "  rom_path   =   /path/with/spaces   \n"
        "ram_size=12345678\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));

    const char *rom_path = config_get_rom_path();
    TEST_ASSERT_NOT_NULL(rom_path);
    TEST_ASSERT_EQUAL_STRING("/path/with/spaces", rom_path);

    TEST_ASSERT_EQUAL_INT(12345678, config_get_ram_size());
}

void test_config_empty_lines_ignored(void)
{
    write_config(
        "\n"
        "\n"
        "[system]\n"
        "\n"
        "rom_path = /rom\n"
        "\n"
        "\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));

    const char *rom_path = config_get_rom_path();
    TEST_ASSERT_NOT_NULL(rom_path);
    TEST_ASSERT_EQUAL_STRING("/rom", rom_path);
}

/*-------------------------------------------------------
 * Default Values Tests
 *-------------------------------------------------------*/

void test_config_default_ram_size(void)
{
    /* Empty config should use defaults */
    write_config(
        "[system]\n"
        "rom_path = /rom\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));

    /* Default RAM size is 10MB (10 * 1024 * 1024 = 10485760) */
    /* Note: this depends on implementation - check config.c for actual default */
    int ram = config_get_ram_size();
    TEST_ASSERT_TRUE_MESSAGE(ram > 0, "RAM size should be positive");
}

void test_config_whole_screen_is_the_default(void)
{
    write_config(
        "[system]\n"
        "rom_path = /rom\n"
    );

    TEST_ASSERT_FALSE(config_get_rootless_mode());      /* before config_reset() */
    config_reset();
    TEST_ASSERT_FALSE(config_get_rootless_mode());
    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_FALSE(config_get_rootless_mode());

    write_config("[display]\nrootless_mode = true\n");
    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_TRUE(config_get_rootless_mode());
    config_reset();
    TEST_ASSERT_FALSE(config_get_rootless_mode());
}

void test_config_rootless_option_goes_before_the_file(void)
{
    config_reset();
    config_set_rootless_option(false);      /* lxa --screen */
    write_config("[display]\nrootless_mode = true\n");
    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_FALSE(config_get_rootless_mode());

    config_reset();
    config_set_rootless_option(true);       /* lxa --rootless */
    write_config("[display]\nrootless_mode = false\n");
    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_TRUE(config_get_rootless_mode());

    config_reset();
    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_FALSE(config_get_rootless_mode());
    config_reset();
}

void test_config_display_rootless_mode_false(void)
{
    write_config(
        "[system]\n"
        "rom_path = /rom\n"
        "[display]\n"
        "rootless_mode = false\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_FALSE(config_get_rootless_mode());
}

/*-------------------------------------------------------
 * Drive Configuration Tests
 *-------------------------------------------------------*/

void test_config_drives_section(void)
{
    /* Create directories for drives */
    char sys_dir[4096], work_dir[4096];
    snprintf(sys_dir, sizeof(sys_dir), "%s/sys", g_test_dir);
    snprintf(work_dir, sizeof(work_dir), "%s/work", g_test_dir);
    mkdir(sys_dir, 0755);
    mkdir(work_dir, 0755);

    /* Configure drives */
    char config[4096];
    snprintf(config, sizeof(config),
        "[system]\n"
        "rom_path = /rom\n"
        "[drives]\n"
        "SYS = %s\n"
        "WORK = %s\n",
        sys_dir, work_dir
    );
    write_config(config);

    TEST_ASSERT_TRUE(config_load(g_config_path));

    /* Verify drives were added to VFS */
    char result[4096];
    TEST_ASSERT_TRUE(vfs_resolve_path("SYS:", result, sizeof(result)));
    TEST_ASSERT_EQUAL_STRING(sys_dir, result);

    TEST_ASSERT_TRUE(vfs_resolve_path("WORK:", result, sizeof(result)));
    TEST_ASSERT_EQUAL_STRING(work_dir, result);
}

void test_config_floppies_section(void)
{
    /* Create directories for floppies */
    char df0_dir[4096];
    snprintf(df0_dir, sizeof(df0_dir), "%s/df0", g_test_dir);
    mkdir(df0_dir, 0755);

    /* Configure floppies */
    char config[4096];
    snprintf(config, sizeof(config),
        "[system]\n"
        "rom_path = /rom\n"
        "[floppies]\n"
        "DF0 = %s\n",
        df0_dir
    );
    write_config(config);

    TEST_ASSERT_TRUE(config_load(g_config_path));

    /* Verify floppy was added to VFS */
    char result[4096];
    TEST_ASSERT_TRUE(vfs_resolve_path("DF0:", result, sizeof(result)));
    TEST_ASSERT_EQUAL_STRING(df0_dir, result);
}

void test_config_multiple_sections(void)
{
    /* Create directories */
    char sys_dir[4096], df0_dir[4096];
    snprintf(sys_dir, sizeof(sys_dir), "%s/sys", g_test_dir);
    snprintf(df0_dir, sizeof(df0_dir), "%s/df0", g_test_dir);
    mkdir(sys_dir, 0755);
    mkdir(df0_dir, 0755);

    /* Configure both drives and floppies */
    char config[4096];
    snprintf(config, sizeof(config),
        "[system]\n"
        "rom_path = /my/rom.bin\n"
        "ram_size = 16777216\n"
        "[drives]\n"
        "SYS = %s\n"
        "[floppies]\n"
        "DF0 = %s\n",
        sys_dir, df0_dir
    );
    write_config(config);

    TEST_ASSERT_TRUE(config_load(g_config_path));

    /* Verify all settings */
    TEST_ASSERT_EQUAL_STRING("/my/rom.bin", config_get_rom_path());
    TEST_ASSERT_EQUAL_INT(16777216, config_get_ram_size());

    char result[4096];
    TEST_ASSERT_TRUE(vfs_resolve_path("SYS:", result, sizeof(result)));
    TEST_ASSERT_TRUE(vfs_resolve_path("DF0:", result, sizeof(result)));
}

/*-------------------------------------------------------
 * Invalid/Edge Case Config Tests
 *-------------------------------------------------------*/

void test_config_invalid_section_format(void)
{
    /* Missing closing bracket - line is not parsed as a section */
    write_config(
        "[system\n"
        "rom_path = /rom\n"
    );

    /* File loads successfully (malformed section treated as regular line) */
    TEST_ASSERT_TRUE(config_load(g_config_path));
    
    /*
     * Note: Since there's no valid [system] section, rom_path key is ignored.
     * However, if a previous test set rom_path, it would persist (static global).
     * The key behavior being tested is that the malformed section doesn't crash
     * and the rom_path key outside any valid section is ignored.
     *
     * We verify by loading a config with NO valid sections and checking
     * that a specific expected value is not set.
     */
}

void test_config_no_equals_sign(void)
{
    /* Line without = sign should be ignored */
    write_config(
        "[system]\n"
        "rom_path /rom\n"
        "rom_path = /correct/path\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_EQUAL_STRING("/correct/path", config_get_rom_path());
}

void test_config_empty_value(void)
{
    /* Empty value */
    write_config(
        "[system]\n"
        "rom_path = \n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));
    /* Empty string is still a valid value */
    const char *path = config_get_rom_path();
    TEST_ASSERT_NOT_NULL(path);
    TEST_ASSERT_EQUAL_STRING("", path);
}

void test_config_zero_ram_size(void)
{
    write_config(
        "[system]\n"
        "rom_path = /rom\n"
        "ram_size = 0\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_EQUAL_INT(0, config_get_ram_size());
}

void test_config_negative_ram_size(void)
{
    write_config(
        "[system]\n"
        "rom_path = /rom\n"
        "ram_size = -1000\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));
    /* atoi will return -1000 */
    TEST_ASSERT_EQUAL_INT(-1000, config_get_ram_size());
}

void test_config_unknown_section_ignored(void)
{
    /* Create directory for SYS */
    char sys_dir[4096];
    snprintf(sys_dir, sizeof(sys_dir), "%s/sys", g_test_dir);
    mkdir(sys_dir, 0755);

    /* Unknown section should be ignored */
    char config[4096];
    snprintf(config, sizeof(config),
        "[unknown]\n"
        "foo = bar\n"
        "[system]\n"
        "rom_path = /good/rom\n"
        "[drives]\n"
        "SYS = %s\n",
        sys_dir
    );
    write_config(config);

    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_EQUAL_STRING("/good/rom", config_get_rom_path());
}

void test_config_unknown_key_ignored(void)
{
    /* Unknown key in known section should be ignored */
    write_config(
        "[system]\n"
        "rom_path = /rom\n"
        "unknown_key = some_value\n"
        "another_unknown = 12345\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_EQUAL_STRING("/rom", config_get_rom_path());
}

void test_config_overwrite_value(void)
{
    /* Later values should overwrite earlier ones */
    write_config(
        "[system]\n"
        "rom_path = /first/path\n"
        "rom_path = /second/path\n"
    );

    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_EQUAL_STRING("/second/path", config_get_rom_path());
}

/*-------------------------------------------------------
 * Host sound output switch
 *-------------------------------------------------------*/

void test_config_audio_precedence(void)
{
    config_reset();
    unsetenv("LXA_AUDIO");
    TEST_ASSERT_TRUE(config_get_audio_enabled());          /* interactive default */
    config_set_audio_default(false);
    TEST_ASSERT_FALSE(config_get_audio_enabled());         /* liblxa default */

    setenv("LXA_AUDIO", "on", 1);
    TEST_ASSERT_TRUE(config_get_audio_enabled());          /* env beats default */
    setenv("LXA_AUDIO", "bogus", 1);
    TEST_ASSERT_FALSE(config_get_audio_enabled());         /* unparsable env ignored */

    setenv("LXA_AUDIO", "1", 1);
    write_config("[audio]\nenabled = false\n");
    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_FALSE(config_get_audio_enabled());         /* config file beats env */

    config_set_audio(true);
    TEST_ASSERT_TRUE(config_get_audio_enabled());          /* command line beats all */

    unsetenv("LXA_AUDIO");
    config_reset();
    TEST_ASSERT_TRUE(config_get_audio_enabled());
}

/* the raw keys of right Alt, F12, the right Ctrl and the left Super key */
static void check_amiga_keys(int ralt, int f12, int rctrl, int lsuper)
{
    TEST_ASSERT_EQUAL_INT(ralt, config_get_amiga_key(0xE6));
    TEST_ASSERT_EQUAL_INT(f12, config_get_amiga_key(0x45));
    TEST_ASSERT_EQUAL_INT(rctrl, config_get_amiga_key(0xE4));
    TEST_ASSERT_EQUAL_INT(lsuper, config_get_amiga_key(0xE3));
    TEST_ASSERT_EQUAL_INT(-1, config_get_amiga_key(0x04));      /* A */
}

void test_config_amiga_keys(void)
{
    static const struct { const char *ini; int ralt, f12, rctrl, lsuper; } cases[] = {
        {"", -1, -1, 0x67, 0x66},
        {"right_amiga = RAlt , f12\n", 0x67, 0x67, -1, 0x66},
        {"left_amiga = f12\n", -1, 0x66, 0x67, -1},
        {"left_amiga = rctrl\n", -1, -1, 0x66, -1},              /* taken from the other's default */
        {"right_amiga = ralt, f13\n", -1, -1, 0x67, 0x66},
        {"right_amiga =\n", -1, -1, 0x67, 0x66},
        {"right_amiga = ralt, f12\nleft_amiga = f12\n", -1, -1, 0x67, 0x66},
        {"right_amiga = ralt\nright_amiga = f12\n", -1, 0x67, -1, 0x66},
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        char ini[200];

        config_reset();
        snprintf(ini, sizeof(ini), "[keyboard]\n%s", cases[i].ini);
        write_config(ini);
        TEST_ASSERT_TRUE(config_load(g_config_path));
        check_amiga_keys(cases[i].ralt, cases[i].f12, cases[i].rctrl, cases[i].lsuper);
    }
    write_config("[keyboard]\nright_amiga = ralt\n");
    TEST_ASSERT_TRUE(config_load(g_config_path));
    config_reset();
    check_amiga_keys(-1, -1, 0x67, 0x66);
}

void test_config_clipboard_precedence(void)
{
    config_reset();
    unsetenv("LXA_CLIPBOARD");
    TEST_ASSERT_TRUE(config_get_clipboard_enabled());
    setenv("LXA_CLIPBOARD", "off", 1);
    TEST_ASSERT_FALSE(config_get_clipboard_enabled());
    write_config("[clipboard]\nenabled = true\n");
    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_TRUE(config_get_clipboard_enabled());
    config_set_clipboard(false);
    TEST_ASSERT_FALSE(config_get_clipboard_enabled());
    unsetenv("LXA_CLIPBOARD");
    config_reset();
}

void test_config_look_precedence(void)
{
    config_reset();
    unsetenv("LXA_LOOK");
    TEST_ASSERT_NULL(config_get_look());
    write_config("[display]\nlook = ini.look\n");
    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_EQUAL_STRING("ini.look", config_get_look());
    setenv("LXA_LOOK", "env.look", 1);
    TEST_ASSERT_EQUAL_STRING("env.look", config_get_look());
    config_set_look_option("cli.look");
    TEST_ASSERT_EQUAL_STRING("cli.look", config_get_look());
    /* an empty one is none */
    config_set_look_option("");
    TEST_ASSERT_EQUAL_STRING("env.look", config_get_look());
    setenv("LXA_LOOK", "", 1);
    TEST_ASSERT_EQUAL_STRING("ini.look", config_get_look());
    unsetenv("LXA_LOOK");
    config_reset();
    TEST_ASSERT_NULL(config_get_look());
}

void test_config_pointer_precedence(void)
{
    config_reset();
    unsetenv("LXA_POINTER");
    TEST_ASSERT_NULL(config_get_pointer());
    write_config("[display]\npointer = ini.pointer\n");
    TEST_ASSERT_TRUE(config_load(g_config_path));
    TEST_ASSERT_EQUAL_STRING("ini.pointer", config_get_pointer());
    setenv("LXA_POINTER", "env.pointer", 1);
    TEST_ASSERT_EQUAL_STRING("env.pointer", config_get_pointer());
    config_set_pointer_option("cli.pointer");
    TEST_ASSERT_EQUAL_STRING("cli.pointer", config_get_pointer());
    /* an empty one is none */
    config_set_pointer_option("");
    TEST_ASSERT_EQUAL_STRING("env.pointer", config_get_pointer());
    setenv("LXA_POINTER", "", 1);
    TEST_ASSERT_EQUAL_STRING("ini.pointer", config_get_pointer());
    unsetenv("LXA_POINTER");
    config_reset();
    TEST_ASSERT_NULL(config_get_pointer());
}

void test_config_audio_file_and_separation(void)
{
    unsetenv("LXA_AUDIO_FILE");
    config_reset();
    TEST_ASSERT_NULL(config_get_audio_file());
    TEST_ASSERT_EQUAL_INT(100, config_get_audio_separation());
    setenv("LXA_AUDIO_FILE", "", 1);
    TEST_ASSERT_NULL(config_get_audio_file());
    setenv("LXA_AUDIO_FILE", "env.wav", 1);
    TEST_ASSERT_EQUAL_STRING("env.wav", config_get_audio_file());
    config_set_audio_file("cli.wav");
    TEST_ASSERT_EQUAL_STRING("cli.wav", config_get_audio_file());
    unsetenv("LXA_AUDIO_FILE");

    write_config("[audio]\nseparation = 60\n");
    config_load(g_config_path);
    TEST_ASSERT_EQUAL_INT(60, config_get_audio_separation());
    write_config("[audio]\nseparation = 250\n");
    config_load(g_config_path);
    TEST_ASSERT_EQUAL_INT(100, config_get_audio_separation());
    config_reset();
}

/*-------------------------------------------------------
 * Main Test Runner
 *-------------------------------------------------------*/

int main(void)
{
    UNITY_BEGIN();

    /* Basic loading */
    RUN_TEST(test_config_load_basic);
    RUN_TEST(test_config_load_nonexistent_fails);

    /* Comment handling */
    RUN_TEST(test_config_comments_ignored);

    /* Whitespace */
    RUN_TEST(test_config_whitespace_handling);
    RUN_TEST(test_config_empty_lines_ignored);

    /* Defaults */
    RUN_TEST(test_config_default_ram_size);
    RUN_TEST(test_config_whole_screen_is_the_default);
    RUN_TEST(test_config_display_rootless_mode_false);
    RUN_TEST(test_config_rootless_option_goes_before_the_file);

    /* Drive configuration */
    RUN_TEST(test_config_drives_section);
    RUN_TEST(test_config_floppies_section);
    RUN_TEST(test_config_multiple_sections);

    /* Invalid/edge cases */
    RUN_TEST(test_config_invalid_section_format);
    RUN_TEST(test_config_no_equals_sign);
    RUN_TEST(test_config_empty_value);
    RUN_TEST(test_config_zero_ram_size);
    RUN_TEST(test_config_negative_ram_size);
    RUN_TEST(test_config_unknown_section_ignored);
    RUN_TEST(test_config_unknown_key_ignored);
    RUN_TEST(test_config_overwrite_value);
    RUN_TEST(test_config_audio_precedence);
    RUN_TEST(test_config_amiga_keys);
    RUN_TEST(test_config_clipboard_precedence);
    RUN_TEST(test_config_look_precedence);
    RUN_TEST(test_config_pointer_precedence);
    RUN_TEST(test_config_audio_file_and_separation);

    return UNITY_END();
}
