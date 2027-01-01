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

/* The places that samples/intuition/simplegtgadget.c gives its gadgets, in the window
 * (golden SimpleGTGadget/simplegtgadget has them from AmigaOS 3.1, too). */
struct Place { int x, y, width, height; };
constexpr Place INTEGER  = {70, 18, 76, 14};    /* its text area: 6 further right, 3 further down */
constexpr Place CYCLE    = {70, 37, 130, 15};
constexpr Place CHECKBOX = {70, 57, 26, 11};
constexpr Place BUTTON   = {148, 75, 84, 16};
constexpr int TEXT_X = INTEGER.x + 6, TEXT_Y = INTEGER.y + 3, LETTER = 8, DIGITS = 3;      /* "250" */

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

    void Click(const Place& gadget) {
        Click(window_info.x + gadget.x + gadget.width / 2, window_info.y + gadget.y + gadget.height / 2);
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
    /* INTEGER_KIND, CYCLE_KIND, CHECKBOX_KIND and BUTTON_KIND: type, number and place; the
     * string gadget is as large as its text area */
    const struct { int type, id; Place place; } expected[] = {
        {0x100 | 4 /* GTYP_GADTOOLS | GTYP_STRGADGET */, 11, {TEXT_X, TEXT_Y, INTEGER.width - 12, INTEGER.height - 6}},
        {0x100 | 1 /* GTYP_GADTOOLS | GTYP_BOOLGADGET */, 12, CYCLE},
        {0x100 | 1, 13, CHECKBOX},
        {0x100 | 1, 14, BUTTON},
    };
    size_t found = 0;
    lxa_gadget_info_t gadget;

    for (int i = 0; i < lxa_get_gadget_count(0); i++) {
        ASSERT_TRUE(lxa_get_gadget_info(0, i, &gadget));
        if (gadget.gadget_id == 0)      /* of the system, or from CreateContext() */
            continue;
        ASSERT_LT(found, std::size(expected));
        EXPECT_EQ(gadget.gadget_type, expected[found].type) << "gadget " << gadget.gadget_id;
        EXPECT_EQ(gadget.gadget_id, expected[found].id);
        EXPECT_EQ(gadget.left - window_info.x, expected[found].place.x) << "gadget " << gadget.gadget_id;
        EXPECT_EQ(gadget.top - window_info.y, expected[found].place.y) << "gadget " << gadget.gadget_id;
        EXPECT_EQ(gadget.width, expected[found].place.width) << "gadget " << gadget.gadget_id;
        EXPECT_EQ(gadget.height, expected[found].place.height) << "gadget " << gadget.gadget_id;
        found++;
    }
    EXPECT_EQ(found, std::size(expected));
}

TEST_F(SimpleGTGadgetTest, ClickButton) {
    ClearOutput();
    Click(BUTTON);
    RunCyclesWithVBlank(20, 100000);
    EXPECT_EQ(GetOutput(), "bought: 250 g, light, beans\n");
}

TEST_F(SimpleGTGadgetTest, ClickCheckbox) {
    ClearOutput();
    Click(CHECKBOX);
    EXPECT_TRUE(WaitForOutputContains("powder: yes\n")) << GetOutput();
    Click(CHECKBOX);
    EXPECT_TRUE(WaitForOutputContains("powder: no\n")) << GetOutput();
}

TEST_F(SimpleGTGadgetTest, ClickCycle) {
    ClearOutput();
    for (int i = 0; i < 4; i++) {
        Click(CYCLE);
        RunCyclesWithVBlank(30, 100000);
    }

    /* each click the next one, and the first after the last */
    EXPECT_EQ(GetOutput(), "roast: medium\nroast: dark\nroast: black\nroast: light\n");
}

TEST_F(SimpleGTGadgetTest, NumberGadgetAcceptsKeyboardInput) {
    Click(INTEGER);
    RunCyclesWithVBlank(20, 100000);

    ClearOutput();
    PressKey(RAWKEY_7, 0);
    RunCyclesWithVBlank(20, 100000);
    PressKey(0x44, 0);
    RunCyclesWithVBlank(60, 100000);

    EXPECT_EQ(GetOutput(), "grams: 2507\n");
}

/* CloseWindow MUST be the last test — it terminates the emulated program. */
TEST_F(SimpleGTGadgetTest, CloseWindow) {
    // Click close gadget (usually at top-left)
    Click(window_info.x + 5, window_info.y + 5);
    RunCyclesWithVBlank(20);
    
    // Program should exit now
    EXPECT_TRUE(lxa_wait_exit(2000)) << "Program should exit after closing window";
    EXPECT_EQ(lxa_get_exit_code(), 0);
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

    void Click(const Place& gadget) {
        Click(window_info.x + gadget.x + gadget.width / 2, window_info.y + gadget.y + gadget.height / 2);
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
    // The bevel border goes all around the checkbox: light above and left, dark below and right
    int left = window_info.x + CHECKBOX.x, top = window_info.y + CHECKBOX.y;
    int right = left + CHECKBOX.width - 1, bottom = top + CHECKBOX.height - 1;

    auto count = [](int x1, int y1, int x2, int y2, int wanted) {
        int found = 0, pen;

        for (int y = y1; y <= y2; y++)
            for (int x = x1; x <= x2; x++)
                found += lxa_read_pixel(x, y, &pen) && pen == wanted;
        return found;
    };
    constexpr int LIGHT = 2, DARK = 1;

    lxa_flush_display();
    /* each line but for the corner where it meets one of the other color */
    EXPECT_EQ(count(left, top, right - 1, top, LIGHT), CHECKBOX.width - 1);
    EXPECT_EQ(count(left, top, left, bottom - 1, LIGHT), CHECKBOX.height - 1);
    EXPECT_EQ(count(left + 1, bottom, right, bottom, DARK), CHECKBOX.width - 1);
    EXPECT_EQ(count(right, top + 1, right, bottom, DARK), CHECKBOX.height - 1);
}

TEST_F(SimpleGTGadgetPixelTest, CheckboxCheckmarkRenderedAfterClick) {
    int inner_x1 = window_info.x + CHECKBOX.x + 3;
    int inner_y1 = window_info.y + CHECKBOX.y + 2;
    int inner_x2 = window_info.x + CHECKBOX.x + CHECKBOX.width - 4;
    int inner_y2 = window_info.y + CHECKBOX.y + CHECKBOX.height - 3;

    lxa_flush_display();
    int before_pixels = CountContentPixels(inner_x1, inner_y1, inner_x2, inner_y2, 0);

    Click(CHECKBOX);
    RunCyclesWithVBlank(20, 100000);
    lxa_flush_display();

    int after_pixels = CountContentPixels(inner_x1, inner_y1, inner_x2, inner_y2, 0);
    EXPECT_GT(after_pixels, before_pixels + 3)
        << "Checkbox interior should gain checkmark pixels after clicking";
}

TEST_F(SimpleGTGadgetPixelTest, NumberGadgetShowsCursorAndTypedDigitImmediately) {
    /* the place behind the digits */
    int cursor_x1 = window_info.x + TEXT_X + DIGITS * LETTER;
    int cursor_y1 = window_info.y + TEXT_Y;
    int cursor_x2 = cursor_x1 + LETTER - 1;
    int cursor_y2 = cursor_y1 + 7;

    lxa_flush_display();
    int before_cursor_pixels = CountContentPixels(cursor_x1, cursor_y1, cursor_x2, cursor_y2, 0);
    EXPECT_EQ(before_cursor_pixels, 0);

    Click(INTEGER);
    RunCyclesWithVBlank(20, 100000);
    lxa_flush_display();

    int active_cursor_pixels = CountContentPixels(cursor_x1, cursor_y1, cursor_x2, cursor_y2, 0);
    EXPECT_GT(active_cursor_pixels, before_cursor_pixels)
        << "Number gadget should draw its caret as soon as it becomes active";

    PressKey(RAWKEY_7, 0);
    RunCyclesWithVBlank(20, 100000);
    lxa_flush_display();

    /* the digit is where the cursor was, and the cursor behind it */
    EXPECT_GT(CountContentPixels(cursor_x1, cursor_y1, cursor_x2, cursor_y2, 0), 0)
        << "Typed digit should be rendered before the number gadget loses focus";
    EXPECT_EQ(CountContentPixels(cursor_x1 + LETTER, cursor_y1, cursor_x2 + LETTER, cursor_y2, 0), active_cursor_pixels);
}

/* ---- Cycle gadget ----
 *
 * On AmigaOS 3.1 there is an arrow image left of a dark line in column 20 and a light one
 * in column 21, both from row 2 to the third from below, and the label is centered right of
 * them (probe gadtools/cyclelabel; golden SimpleGTGadget/simplegtgadget has this gadget).
 */
TEST_F(SimpleGTGadgetPixelTest, CycleGadgetHasAnArrowLeftOfItsLines)
{
    int gad_left = window_info.x + CYCLE.x;
    int gad_top  = window_info.y + CYCLE.y;

    lxa_flush_display();
    int icon_pixels = CountContentPixels(gad_left + 2, gad_top + 1, gad_left + 19, gad_top + CYCLE.height - 2, 0);
    EXPECT_GT(icon_pixels, 4)
        << "the cycle gadget should have an image between its frame and column 20";
}

TEST_F(SimpleGTGadgetPixelTest, CycleGadgetLines)
{
    int gad_left = window_info.x + CYCLE.x;
    int gad_top  = window_info.y + CYCLE.y;

    lxa_flush_display();
    for (int y = 2; y <= CYCLE.height - 3; y++) {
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
    int gad_left = window_info.x + CYCLE.x;
    int gad_top  = window_info.y + CYCLE.y;

    int right_x1 = gad_left + CYCLE.width - 12;
    int right_y1 = gad_top  + 3;
    int right_x2 = gad_left + CYCLE.width - 3;   /* the 3.1 button frame is 2 pixels wide on the right */
    int right_y2 = gad_top  + CYCLE.height - 4;

    lxa_flush_display();
    int right_pixels = CountContentPixels(right_x1, right_y1, right_x2, right_y2, 0);
    EXPECT_LE(right_pixels, 4)
        << "Cycle gadget right edge should not have a drop-down arrow (Amiga style = no dropdown)";
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
