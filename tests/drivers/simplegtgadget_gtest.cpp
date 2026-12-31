/**
 * simplegtgadget_gtest.cpp - Google Test version of SimpleGTGadget test
 *
 * Tests GadTools gadget creation and interaction.
 *
 * Phase 107: Both fixtures use SetUpTestSuite() to load SimpleGTGadget once,
 * avoiding redundant emulator init + program load per test case.
 * CloseWindow must be the last test in the behavioral fixture since it
 * terminates the emulated program. Tests that previously closed the window
 * (ClickButton, ClickCheckbox, ClickCycle, NumberGadgetAcceptsKeyboardInput)
 * have been refactored to verify gadget interaction without exiting.
 */

#include "lxa_test.h"

using namespace lxa::testing;

#define RAWKEY_7 0x07

/* Gadget positions from the sample (AmigaOS 3.1 geometry, Phase 223):
 * BASE = 20 + WBorTop + (FontYSize + 1) = 20 + 2 + (8 + 1) = 31
 *
 * Button:   (20, 31), size 120x14
 * Checkbox: (20, 51), size 26x11
 * Integer:  (80, 71), size 80x14; its string area is (86, 74) 68x8
 * Cycle:    (80, 91), size 120x14
 */

// ============================================================================
// Behavioral tests (rootless mode - default)
// ============================================================================

class SimpleGTGadgetTest : public ::testing::Test {
protected:
    /* ---- Shared state (lives for the entire test suite) ---- */
    static bool s_setup_ok;
    static lxa_window_info_t s_window_info;
    static std::string s_ram_dir;
    static std::string s_t_dir;
    static std::string s_env_dir;

    static void SetUpTestSuite() {
        s_setup_ok = false;

        setenv("LXA_PREFIX", LXA_TEST_PREFIX, 1);

        lxa_config_t config;
        memset(&config, 0, sizeof(config));
        config.headless = true;
        config.verbose  = false;
        config.rootless = true;

        config.rom_path = FindRomPath();
        if (!config.rom_path) {
            fprintf(stderr, "SimpleGTGadgetTest: could not find lxa.rom\n");
            return;
        }

        if (lxa_init(&config) != 0) {
            fprintf(stderr, "SimpleGTGadgetTest: lxa_init() failed\n");
            return;
        }

        AddSystemAssigns();
        if (const char* sys = FindSystemPath()) lxa_add_assign("System", sys);

        char ram[] = "/tmp/lxa_test_RAM_XXXXXX";
        if (mkdtemp(ram)) { s_ram_dir = ram; lxa_add_drive("RAM", ram); }
        char tdir[] = "/tmp/lxa_test_T_XXXXXX";
        if (mkdtemp(tdir)) { s_t_dir = tdir; lxa_add_assign("T", tdir); }
        char edir[] = "/tmp/lxa_test_ENV_XXXXXX";
        if (mkdtemp(edir)) {
            s_env_dir = edir;
            lxa_add_assign("ENV", edir);
            lxa_add_assign("ENVARC", edir);
        }

        /* Load SimpleGTGadget */
        if (lxa_load_program("SYS:SimpleGTGadget", "") != 0) {
            fprintf(stderr, "SimpleGTGadgetTest: failed to load SimpleGTGadget\n");
            lxa_shutdown();
            return;
        }

        if (!lxa_wait_windows(1, 5000)) {
            fprintf(stderr, "SimpleGTGadgetTest: window did not open\n");
            lxa_shutdown();
            return;
        }

        if (!lxa_get_window_info(0, &s_window_info)) {
            fprintf(stderr, "SimpleGTGadgetTest: could not get window info\n");
            lxa_shutdown();
            return;
        }

        /* Wait for program to initialize, render, and flush startup output */
        for (int i = 0; i < 100; i++)
            lxa_run_cycles(10000);

        /* Extra VBlanks for rendering to settle */
        for (int i = 0; i < 30; i++) {
            lxa_trigger_vblank();
            lxa_run_cycles(100000);
        }

        s_setup_ok = true;
    }

    static void TearDownTestSuite() {
        lxa_capture_screen(LXA_SCREENSHOTS_DIR "/simplegtgadget-behavior.png");
        lxa_shutdown();

        auto rm = [](std::string& d) {
            if (!d.empty()) {
                std::string cmd = "rm -rf " + d;
                system(cmd.c_str());
                d.clear();
            }
        };
        rm(s_ram_dir);
        rm(s_t_dir);
        rm(s_env_dir);
    }

    /* ---- Per-test hooks ---- */
    void SetUp() override {
        if (!s_setup_ok) GTEST_SKIP() << "Suite setup failed";
    }

    /* Convenience accessors */
    lxa_window_info_t& window_info = s_window_info;

    void RunCyclesWithVBlank(int iterations = 20, int cycles_per_iteration = 50000) {
        for (int i = 0; i < iterations; i++) {
            lxa_trigger_vblank();
            lxa_run_cycles(cycles_per_iteration);
        }
    }

    void Click(int x, int y, int button = LXA_MOUSE_LEFT) {
        lxa_inject_mouse_click(x, y, button);
    }

    void PressKey(int rawkey, int qualifier) {
        lxa_inject_keypress(rawkey, qualifier);
    }

    std::string GetOutput() {
        char buf[65536];
        lxa_get_output(buf, sizeof(buf));
        return std::string(buf);
    }
    void ClearOutput() { lxa_clear_output(); }

    bool WaitForOutputContains(const char* needle, int iterations = 60, int vblanks = 2) {
        for (int i = 0; i < iterations; i++) {
            std::string output = GetOutput();
            if (output.find(needle) != std::string::npos) {
                return true;
            }
            RunCyclesWithVBlank(vblanks, 100000);
        }
        return GetOutput().find(needle) != std::string::npos;
    }
};

/* Static member definitions */
bool                SimpleGTGadgetTest::s_setup_ok = false;
lxa_window_info_t   SimpleGTGadgetTest::s_window_info = {};
std::string         SimpleGTGadgetTest::s_ram_dir;
std::string         SimpleGTGadgetTest::s_t_dir;
std::string         SimpleGTGadgetTest::s_env_dir;

/* ----- Tests: non-destructive first, CloseWindow last ----- */

TEST_F(SimpleGTGadgetTest, GadgetCreation) {
    std::string output = GetOutput();
    EXPECT_NE(output.find("Created BUTTON_KIND gadget"), std::string::npos);
    EXPECT_NE(output.find("Created CHECKBOX_KIND gadget"), std::string::npos);
    EXPECT_NE(output.find("Created INTEGER_KIND gadget"), std::string::npos);
    EXPECT_NE(output.find("Created CYCLE_KIND gadget"), std::string::npos);
}

TEST_F(SimpleGTGadgetTest, ClickButton) {
    // Button is at (20, 40) in the window, size 120x14.
    int clickX = window_info.x + 20 + 60;  // center of 120px wide button
    int clickY = window_info.y + 31 + 7;   // center of 14px tall button
    
    ClearOutput();
    Click(clickX, clickY);
    RunCyclesWithVBlank(20, 100000);

    std::string output = GetOutput();
    EXPECT_NE(output.find("gadget ID 1"), std::string::npos)
        << "Button click should produce gadget ID 1 event. Output: " << output;
}

TEST_F(SimpleGTGadgetTest, ClickCheckbox) {
    // Checkbox is at (20, 60) in the window, size 26x11.
    int clickX = window_info.x + 20 + 13;   // center of 26px wide gadget
    int clickY = window_info.y + 51 + 5;    // center of 11px tall gadget

    ClearOutput();
    Click(clickX, clickY);
    ASSERT_TRUE(WaitForOutputContains("gadget ID 2")) << GetOutput();

    std::string output = GetOutput();
    EXPECT_NE(output.find("gadget ID 2"), std::string::npos)
        << output;
}

TEST_F(SimpleGTGadgetTest, ClickCycle) {
    // Cycle is at (80, 100) in the window, size 120x14.
    int clickX = window_info.x + 80 + 60;  // center of 120px wide gadget
    int clickY = window_info.y + 91 + 7;  // center of 14px tall gadget

    ClearOutput();
    Click(clickX, clickY);
    RunCyclesWithVBlank(30, 100000);
    Click(clickX, clickY);
    RunCyclesWithVBlank(30, 100000);

    std::string output = GetOutput();
    EXPECT_NE(output.find("gadget ID 4"), std::string::npos)
        << output;
    EXPECT_NE(output.find("code 1"), std::string::npos)
        << output;
}

TEST_F(SimpleGTGadgetTest, NumberGadgetAcceptsKeyboardInput) {
    int clickX = window_info.x + 80 + 40;
    int clickY = window_info.y + 71 + 7;

    Click(clickX, clickY);
    RunCyclesWithVBlank(20, 100000);

    ClearOutput();
    PressKey(RAWKEY_7, 0);
    RunCyclesWithVBlank(20, 100000);
    PressKey(0x44, 0);
    RunCyclesWithVBlank(60, 100000);

    std::string output = GetOutput();
    EXPECT_NE(output.find("IDCMP_GADGETUP: gadget ID 3"), std::string::npos)
        << output;
}

/* CloseWindow MUST be the last test — it terminates the emulated program. */
TEST_F(SimpleGTGadgetTest, CloseWindow) {
    // Click close gadget (usually at top-left)
    Click(window_info.x + 5, window_info.y + 5);
    RunCyclesWithVBlank(20);
    
    // Program should exit now
    EXPECT_TRUE(lxa_wait_exit(2000)) << "Program should exit after closing window";
}

// ============================================================================
// Pixel verification tests (non-rootless mode)
// ============================================================================

class SimpleGTGadgetPixelTest : public ::testing::Test {
protected:
    /* ---- Shared state (lives for the entire test suite) ---- */
    static bool s_setup_ok;
    static lxa_window_info_t s_window_info;
    static std::string s_ram_dir;
    static std::string s_t_dir;
    static std::string s_env_dir;

    static void SetUpTestSuite() {
        s_setup_ok = false;

        setenv("LXA_PREFIX", LXA_TEST_PREFIX, 1);

        lxa_config_t config;
        memset(&config, 0, sizeof(config));
        config.headless = true;
        config.verbose  = false;
        config.rootless = false;  /* Non-rootless for pixel verification */

        config.rom_path = FindRomPath();
        if (!config.rom_path) {
            fprintf(stderr, "SimpleGTGadgetPixelTest: could not find lxa.rom\n");
            return;
        }

        if (lxa_init(&config) != 0) {
            fprintf(stderr, "SimpleGTGadgetPixelTest: lxa_init() failed\n");
            return;
        }

        AddSystemAssigns();
        if (const char* sys = FindSystemPath()) lxa_add_assign("System", sys);

        char ram[] = "/tmp/lxa_test_RAM_XXXXXX";
        if (mkdtemp(ram)) { s_ram_dir = ram; lxa_add_drive("RAM", ram); }
        char tdir[] = "/tmp/lxa_test_T_XXXXXX";
        if (mkdtemp(tdir)) { s_t_dir = tdir; lxa_add_assign("T", tdir); }
        char edir[] = "/tmp/lxa_test_ENV_XXXXXX";
        if (mkdtemp(edir)) {
            s_env_dir = edir;
            lxa_add_assign("ENV", edir);
            lxa_add_assign("ENVARC", edir);
        }

        /* Load SimpleGTGadget */
        if (lxa_load_program("SYS:SimpleGTGadget", "") != 0) {
            fprintf(stderr, "SimpleGTGadgetPixelTest: failed to load SimpleGTGadget\n");
            lxa_shutdown();
            return;
        }

        if (!lxa_wait_windows(1, 5000)) {
            fprintf(stderr, "SimpleGTGadgetPixelTest: window did not open\n");
            lxa_shutdown();
            return;
        }

        if (!lxa_get_window_info(0, &s_window_info)) {
            fprintf(stderr, "SimpleGTGadgetPixelTest: could not get window info\n");
            lxa_shutdown();
            return;
        }

        /* Wait for program to initialize */
        for (int i = 0; i < 100; i++)
            lxa_run_cycles(10000);

        /* Trigger extra VBlanks to ensure planar->chunky conversion */
        for (int i = 0; i < 50; i++) {
            lxa_trigger_vblank();
            lxa_run_cycles(100000);
        }

        s_setup_ok = true;
    }

    static void TearDownTestSuite() {
        lxa_capture_screen(LXA_SCREENSHOTS_DIR "/simplegtgadget-pixels.png");
        lxa_shutdown();

        auto rm = [](std::string& d) {
            if (!d.empty()) {
                std::string cmd = "rm -rf " + d;
                system(cmd.c_str());
                d.clear();
            }
        };
        rm(s_ram_dir);
        rm(s_t_dir);
        rm(s_env_dir);
    }

    /* ---- Per-test hooks ---- */
    void SetUp() override {
        if (!s_setup_ok) GTEST_SKIP() << "Suite setup failed";
    }

    /* Convenience accessors */
    lxa_window_info_t& window_info = s_window_info;

    void RunCyclesWithVBlank(int iterations = 20, int cycles_per_iteration = 50000) {
        for (int i = 0; i < iterations; i++) {
            lxa_trigger_vblank();
            lxa_run_cycles(cycles_per_iteration);
        }
    }

    void Click(int x, int y, int button = LXA_MOUSE_LEFT) {
        lxa_inject_mouse_click(x, y, button);
    }

    void PressKey(int rawkey, int qualifier) {
        lxa_inject_keypress(rawkey, qualifier);
    }

    int CountContentPixels(int x1, int y1, int x2, int y2, int bg_color = 0) {
        lxa_flush_display();
        int count = 0;
        for (int y = y1; y <= y2; y++) {
            for (int x = x1; x <= x2; x++) {
                int pen;
                if (lxa_read_pixel(x, y, &pen) && pen != bg_color) {
                    count++;
                }
            }
        }
        return count;
    }
};

/* Static member definitions */
bool                SimpleGTGadgetPixelTest::s_setup_ok = false;
lxa_window_info_t   SimpleGTGadgetPixelTest::s_window_info = {};
std::string         SimpleGTGadgetPixelTest::s_ram_dir;
std::string         SimpleGTGadgetPixelTest::s_t_dir;
std::string         SimpleGTGadgetPixelTest::s_env_dir;

/* ----- Pixel tests ----- */

TEST_F(SimpleGTGadgetPixelTest, CheckboxBorderRendered) {
    // Checkbox gadget at (20, 60) size 26x11 should have a bevel border
    // The bevel border adds visible non-background pixels around the checkbox area
    lxa_flush_display();
    
    int checkbox_content = CountContentPixels(
        window_info.x + 20,
        window_info.y + 51,
        window_info.x + 20 + 25,  // 26px wide
        window_info.y + 51 + 10,  // 11px tall
        0  // background pen
    );
    EXPECT_GT(checkbox_content, 0)
        << "Checkbox should have visible border/bevel pixels (non-background content)";
}

TEST_F(SimpleGTGadgetPixelTest, CheckboxCheckmarkRenderedAfterClick) {
    int inner_x1 = window_info.x + 20 + 3;
    int inner_y1 = window_info.y + 51 + 2;
    int inner_x2 = window_info.x + 20 + 22;
    int inner_y2 = window_info.y + 51 + 8;
    int clickX = window_info.x + 20 + 13;
    int clickY = window_info.y + 51 + 5;

    lxa_flush_display();
    int before_pixels = CountContentPixels(inner_x1, inner_y1, inner_x2, inner_y2, 0);

    Click(clickX, clickY);
    RunCyclesWithVBlank(20, 100000);
    lxa_flush_display();

    int after_pixels = CountContentPixels(inner_x1, inner_y1, inner_x2, inner_y2, 0);
    EXPECT_GT(after_pixels, before_pixels + 3)
        << "Checkbox interior should gain checkmark pixels after clicking";
}

TEST_F(SimpleGTGadgetPixelTest, NumberGadgetShowsCursorAndTypedDigitImmediately) {
    int clickX = window_info.x + 80 + 40;
    int clickY = window_info.y + 71 + 7;
    int cursor_x1 = window_info.x + 86 + 16;
    int cursor_y1 = window_info.y + 74 + 1;
    int cursor_x2 = cursor_x1 + 4;
    int cursor_y2 = cursor_y1 + 7;
    int typed_x1 = window_info.x + 86 + 16;
    int typed_y1 = window_info.y + 74 + 1;
    int typed_x2 = typed_x1 + 12;
    int typed_y2 = typed_y1 + 7;

    lxa_flush_display();
    int before_cursor_pixels = CountContentPixels(cursor_x1, cursor_y1, cursor_x2, cursor_y2, 0);
    int before_typed_pixels = CountContentPixels(typed_x1, typed_y1, typed_x2, typed_y2, 0);

    Click(clickX, clickY);
    RunCyclesWithVBlank(20, 100000);
    lxa_flush_display();

    int active_cursor_pixels = CountContentPixels(cursor_x1, cursor_y1, cursor_x2, cursor_y2, 0);
    EXPECT_GT(active_cursor_pixels, before_cursor_pixels)
        << "Number gadget should draw its caret as soon as it becomes active";

    PressKey(RAWKEY_7, 0);
    RunCyclesWithVBlank(20, 100000);
    lxa_flush_display();

    int after_typed_pixels = CountContentPixels(typed_x1, typed_y1, typed_x2, typed_y2, 0);
    EXPECT_GT(after_typed_pixels, before_typed_pixels)
        << "Typed digit should be rendered before the number gadget loses focus";
}

/* ---- Cycle gadget: 120x14 at 80,91 in the window ----
 *
 * On AmigaOS 3.1 there is an arrow image left of a dark line in column 20 and a light one
 * in column 21, both from row 2 to 11 in a gadget 14 high, and the label is centered right of
 * them (probe gadtools/cyclelabel; golden SimpleGTGadget/simplegtgadget has this gadget).
 */
TEST_F(SimpleGTGadgetPixelTest, CycleGadgetHasAnArrowLeftOfItsLines)
{
    int gad_left = window_info.x + 80;
    int gad_top  = window_info.y + 91;

    lxa_flush_display();
    int icon_pixels = CountContentPixels(gad_left + 2, gad_top + 1, gad_left + 19, gad_top + 12, 0);
    EXPECT_GT(icon_pixels, 4)
        << "the cycle gadget should have an image between its frame and column 20";
}

TEST_F(SimpleGTGadgetPixelTest, CycleGadgetLines)
{
    int gad_left = window_info.x + 80;
    int gad_top  = window_info.y + 91;

    lxa_flush_display();
    for (int y = 2; y <= 11; y++) {
        int dark = -1, light = -1;
        lxa_read_pixel(gad_left + 20, gad_top + y, &dark);
        lxa_read_pixel(gad_left + 21, gad_top + y, &light);
        EXPECT_EQ(dark, 1) << "row " << y;
        EXPECT_EQ(light, 2) << "row " << y;
    }
}

TEST_F(SimpleGTGadgetPixelTest, CycleGadgetNoDropDownArrowOnRightEdge)
{
    /* The rightmost inner region (last 12 pixels) should contain only
     * label text pixels (sparse), not a filled drop-down arrow block.
     * A drop-down arrow would fill a dense rectangle; text is sparse. */
    int gad_left = window_info.x + 80;
    int gad_top  = window_info.y + 91;

    int right_x1 = gad_left + 120 - 12;
    int right_y1 = gad_top  + 3;
    int right_x2 = gad_left + 120 - 3;   /* the 3.1 button frame is 2 pixels wide on the right */
    int right_y2 = gad_top  + 10;

    lxa_flush_display();
    int right_pixels = CountContentPixels(right_x1, right_y1, right_x2, right_y2, 0);
    EXPECT_LE(right_pixels, 4)
        << "Cycle gadget right edge should not have a drop-down arrow (Amiga style = no dropdown)";
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
