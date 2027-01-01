/**
 * gadtoolsgadgets_gtest.cpp - Google Test driver for GadToolsGadgets sample
 *
 * Tests GadTools gadget creation with STRING_KIND, SLIDER_KIND, and BUTTON_KIND.
 * Verifies that CreateGadgetA correctly allocates StringInfo for string gadgets.
 * Pixel tests verify bevel borders and text labels are rendered.
 */

#include "lxa_test.h"

using namespace lxa::testing;

/* Standard Workbench pens */
constexpr int PEN_GREY  = 0;  /* Background */
constexpr int PEN_BLACK = 1;  /* Shadow */
constexpr int PEN_WHITE = 2;  /* Shine */
constexpr int PEN_BLUE  = 3;  /* Blue */

constexpr int TITLE_BAR_HEIGHT = 11;

constexpr int RAWKEY_E = 0x12, RAWKEY_T = 0x14, RAWKEY_P = 0x19, RAWKEY_M = 0x37, RAWKEY_TAB = 0x42;
constexpr int IEQUALIFIER_LSHIFT = 0x0001;

/* gadget types, intuition/intuition.h */
constexpr int GTYP_BOOLGADGET = 0x0001, GTYP_PROPGADGET = 0x0003, GTYP_STRGADGET = 0x0004;
constexpr int GTYP_GADTOOLS = 0x0100, GTYP_SYSGADGET = 0x8000;

/* The places that samples/intuition/gadtoolsgadgets.c gives its gadgets, in the window
 * (golden GadToolsGadgets/gadtoolsgadgets has them from AmigaOS 3.1, too):
 *   three strings, 210x14 from x 100, their text areas 198x8 from (106, top + 3)
 *   button "Middle" (100, 76) 90x13
 *   slider (100, 94) 180x11, its container (104, 96) 172x7, the level right of it at x 288 */
constexpr int LEFT          = 100;
constexpr int STRING_WIDTH  = 210;
constexpr int STRING_HEIGHT = 14;
constexpr int STR0_TOP      = 19;
constexpr int STR1_TOP      = 38;
constexpr int STR2_TOP      = 57;
constexpr int BUTTON_TOP    = 76;
constexpr int BUTTON_WIDTH  = 90;
constexpr int BUTTON_HEIGHT = 13;
constexpr int SLIDER_TOP    = 94;
constexpr int SLIDER_WIDTH  = 180;
constexpr int SLIDER_HEIGHT = 11;

// ============================================================================
// Functional Tests - verify gadget creation and event handling via output
// ============================================================================

class GadToolsGadgetsTest : public LxaUITest {
protected:
    std::string output;
    std::vector<std::string> written;       /* every text on the screen */
    bool program_exited = false;

    bool WaitForOutputContains(const char* needle, int iterations = 60, int vblanks = 2) {
        for (int i = 0; i < iterations; i++) {
            output = GetOutput();
            if (output.find(needle) != std::string::npos) {
                return true;
            }
            RunCyclesWithVBlank(vblanks, 100000);
        }

        output = GetOutput();
        return output.find(needle) != std::string::npos;
    }

    std::string DrainOutputAfterClose(int wait_ms = 3000) {
        EXPECT_TRUE(lxa_wait_exit(wait_ms)) << "Program should exit after close window";
        program_exited = true;
        RunCyclesWithVBlank(5, 100000);
        return GetOutput();
    }

    bool Written(const char *text) {
        return std::find(written.begin(), written.end(), text) != written.end();
    }

    void ClickSlider(int x) {
        Click(window_info.x + LEFT + x, window_info.y + SLIDER_TOP + SLIDER_HEIGHT / 2);
    }

    void ClickButton() {
        Click(window_info.x + LEFT + BUTTON_WIDTH / 2, window_info.y + BUTTON_TOP + BUTTON_HEIGHT / 2);
    }

    void ClickString(int top) {
        Click(window_info.x + LEFT + STRING_WIDTH / 2, window_info.y + top + STRING_HEIGHT / 2);
    }

    void SetUp() override {
        LxaUITest::SetUp();
        lxa_set_text_hook([](const char *s, int n, int, int, void *ud) {
            ((std::vector<std::string>*)ud)->push_back(std::string(s, n));
        }, &written);

        /* Load the GadToolsGadgets program (now interactive with event loop) */
        ASSERT_EQ(lxa_load_program("SYS:GadToolsGadgets", ""), 0)
            << "Failed to load GadToolsGadgets";

        /* Wait for window to open */
        ASSERT_TRUE(WaitForWindows(1, 5000))
            << "Window did not open within 5 seconds";
        ASSERT_TRUE(GetWindowInfo(0, &window_info))
            << "Could not get window info";

        /* The program says so when its gadgets are drawn */
        ASSERT_TRUE(WaitForOutputContains("ready\n"));
    }

    void TearDown() override {
        if (!program_exited) {
            /* Close the window to let the program exit cleanly */
            lxa_click_close_gadget(0);
            RunCyclesWithVBlank(10, 50000);
            lxa_wait_exit(3000);
        }

        lxa_clear_text_hook();
        LxaUITest::TearDown();
    }
};

TEST_F(GadToolsGadgetsTest, AllGadgetsCreated) {
    /* what follows the system gadgets: the context, then each kind with its parts */
    struct { int type, id, left, top, width, height; } expected[] = {
        {GTYP_GADTOOLS, 0, 0, 0, 0, 0},                                         /* CreateContext() */
        {GTYP_GADTOOLS | GTYP_STRGADGET, 0, 106, STR0_TOP + 3, 198, 8},
        {GTYP_GADTOOLS | GTYP_STRGADGET, 1, 106, STR1_TOP + 3, 198, 8},
        {GTYP_GADTOOLS | GTYP_STRGADGET, 2, 106, STR2_TOP + 3, 198, 8},
        {GTYP_GADTOOLS | GTYP_BOOLGADGET, 3, LEFT, BUTTON_TOP, BUTTON_WIDTH, BUTTON_HEIGHT},
        {GTYP_GADTOOLS | GTYP_PROPGADGET, 4, 104, SLIDER_TOP + 2, 172, 7},
        {GTYP_GADTOOLS, 4, LEFT, SLIDER_TOP, SLIDER_WIDTH, SLIDER_HEIGHT},      /* its frame and name */
    };
    std::vector<lxa_gadget_info_t> own;

    for (const lxa_gadget_info_t& gadget : GetGadgets())
        if (!(gadget.gadget_type & GTYP_SYSGADGET))
            own.push_back(gadget);
    ASSERT_EQ(own.size(), std::size(expected));
    for (size_t i = 0; i < own.size(); i++) {
        EXPECT_EQ(own[i].gadget_type, expected[i].type) << "gadget " << i;
        EXPECT_EQ(own[i].gadget_id, expected[i].id) << "gadget " << i;
        EXPECT_EQ(own[i].left - window_info.x, expected[i].left) << "gadget " << i;
        EXPECT_EQ(own[i].top - window_info.y, expected[i].top) << "gadget " << i;
        EXPECT_EQ(own[i].width, expected[i].width) << "gadget " << i;
        EXPECT_EQ(own[i].height, expected[i].height) << "gadget " << i;
    }
}

TEST_F(GadToolsGadgetsTest, WindowOpened) {
    EXPECT_STREQ(window_info.title, "Radio");
    EXPECT_EQ(window_info.width, 392);
    EXPECT_EQ(window_info.height, 141);
}

TEST_F(GadToolsGadgetsTest, RootlessWindowShowsContent) {
    EXPECT_EQ(lxa_get_window_count(), 1)
        << "Exactly one rootless window should be tracked";

    int content = lxa_get_window_content(0);
    EXPECT_GT(content, 0)
        << "Rootless window should contain rendered gadget pixels";
}

TEST_F(GadToolsGadgetsTest, GadgetsRefreshed) {
    for (const char *text : {"Station", "Radio Lyngby", "Program", "Weather at sea", "Speaker", "Inger", "Middle", "Tone", " 7"})
        EXPECT_TRUE(Written(text)) << text;
}

TEST_F(GadToolsGadgetsTest, EventLoopEntered) {
    /* it waits, and answers a key */
    RunCyclesWithVBlank(50, 100000);
    EXPECT_TRUE(lxa_is_running());
    PressKey(RAWKEY_M, 0);
    EXPECT_TRUE(WaitForOutputContains("tone 15, by key\n")) << output;
}

TEST_F(GadToolsGadgetsTest, ButtonClick) {
    ClickButton();
    RunCyclesWithVBlank(20, 100000);
    lxa_click_close_gadget(0);
    std::string click_output = DrainOutputAfterClose();
    EXPECT_NE(click_output.find("tone 15, by button\n"), std::string::npos) << click_output;
    EXPECT_TRUE(Written("15")) << "GT_SetGadgetAttrs() shows the new level";
}

TEST_F(GadToolsGadgetsTest, ButtonClickCompletesWithinOneVBlank) {
    /* Let the task settle into WaitPort() before injecting the click.
     * Click() already drives the minimal move/down/up VBlank pipeline, so
     * this regression verifies the app does not need extra post-click delay
     * beyond that helper before shutdown. */
    WaitForEventLoop(100, 10000);

    ClearOutput();

    ClickButton();

    lxa_click_close_gadget(0);
    std::string handled_output = DrainOutputAfterClose();

    EXPECT_NE(handled_output.find("tone 15, by button\n"), std::string::npos)
        << "Button click should be handled without extra post-click settling beyond Click(). Output: "
        << handled_output;
}

TEST_F(GadToolsGadgetsTest, CloseWindow) {
    /* Close the window and verify the program handles it */
    ClearOutput();
    lxa_click_close_gadget(0);
    RunCyclesWithVBlank(10, 50000);

    /* Wait for program exit */
    EXPECT_TRUE(lxa_wait_exit(3000))
        << "Program should exit after close window";
    program_exited = true;

    EXPECT_EQ(GetOutput(), "close\n");
    EXPECT_EQ(lxa_get_exit_code(), 0);
    EXPECT_EQ(lxa_get_window_count(), 0);
}

TEST_F(GadToolsGadgetsTest, SliderClick) {
    /* The level is 7 of 0 to 30: a click far right of the knob makes it one more, as on
     * AmigaOS 3.1, and GadTools shows the new level and tells the program. */
    ClickSlider(150);
    RunCyclesWithVBlank(20, 100000);
    lxa_click_close_gadget(0);
    std::string click_output = DrainOutputAfterClose();
    EXPECT_NE(click_output.find("ready\ntone 8, by slider\nclose\n"), std::string::npos) << click_output;
    EXPECT_TRUE(Written(" 8"));
}

TEST_F(GadToolsGadgetsTest, SliderDrag) {
    /* Drag the knob, which is at 45 for level 7, to the right. The program gets a
     * MOUSEMOVE message for each new level on the way. */
    int y = window_info.y + SLIDER_TOP + SLIDER_HEIGHT / 2;
    int left = window_info.x + LEFT;

    lxa_inject_drag(left + 45, y, left + 155, y, LXA_MOUSE_LEFT, 5);
    RunCyclesWithVBlank(50, 100000);
    lxa_click_close_gadget(0);
    std::string after = DrainOutputAfterClose();

    std::vector<int> levels;
    for (size_t pos = 0; (pos = after.find("tone ", pos)) != std::string::npos; pos++)
        levels.push_back(atoi(after.c_str() + pos + 5));
    ASSERT_GE(levels.size(), 2u)
        << "Slider drag should produce multiple messages (MOUSEMOVE). Output: " << after;
    EXPECT_TRUE(std::is_sorted(levels.begin(), levels.end())) << after;
    EXPECT_GT(levels.front(), 7) << after;
    EXPECT_EQ(levels.back(), 27) << "110 pixels further, as on AmigaOS 3.1. Output: " << after;
}

TEST_F(GadToolsGadgetsTest, ButtonResetsSlider) {
    /* First click slider to change its level, then click button to set it to 15.  The next
     * click on the slider goes on from there. */
    ClickSlider(170);
    RunCyclesWithVBlank(15, 100000);

    ClickButton();
    RunCyclesWithVBlank(20, 100000);

    ClickSlider(170);
    RunCyclesWithVBlank(15, 100000);

    lxa_click_close_gadget(0);
    std::string btn_output = DrainOutputAfterClose();
    EXPECT_NE(btn_output.find("tone 8, by slider\ntone 15, by button\ntone 16, by slider\n"), std::string::npos) << btn_output;
}

TEST_F(GadToolsGadgetsTest, DepthGadgetClick) {
    /* Click the depth gadget (top-right of window) and verify the window
     * still works afterward.  With only one window, WindowToBack has no
     * visible effect, but we verify: no crash, no hang, window still
     * responds to the close gadget afterward.
     * Depth gadget: rightmost 18px of title bar. */
    int gadWidth = 18;
    int depth_cx = window_info.x + window_info.width - gadWidth / 2;
    int depth_cy = window_info.y + TITLE_BAR_HEIGHT / 2;

    Click(depth_cx, depth_cy);
    RunCyclesWithVBlank(10, 100000);

    /* Window should still be responsive — close it */
    ClearOutput();
    lxa_click_close_gadget(0);
    RunCyclesWithVBlank(10, 50000);
    EXPECT_TRUE(lxa_wait_exit(3000))
        << "Program should exit after close window (depth gadget did not break it)";
    program_exited = true;

    std::string close_output = GetOutput();
    EXPECT_NE(close_output.find("close\n"), std::string::npos)
        << "IDCMP_CLOSEWINDOW should still be delivered after depth gadget click";
}

TEST_F(GadToolsGadgetsTest, ResizeDragKeepsWindowResponsive) {
    constexpr int size_gadget_w = 18;
    constexpr int size_gadget_h = 10;
    int start_x = window_info.x + window_info.width - (size_gadget_w / 2);
    int start_y = window_info.y + window_info.height - (size_gadget_h / 2);
    int end_x = start_x + 32;
    int end_y = start_y + 18;

    ASSERT_TRUE(lxa_inject_drag(start_x, start_y, end_x, end_y, LXA_MOUSE_LEFT, 4));
    RunCyclesWithVBlank(20, 100000);

    ClearOutput();
    lxa_click_close_gadget(0);
    RunCyclesWithVBlank(10, 50000);
    EXPECT_TRUE(lxa_wait_exit(3000))
        << "Window should remain responsive after a resize drag";
    program_exited = true;

    std::string close_output = GetOutput();
    EXPECT_NE(close_output.find("close\n"), std::string::npos)
        << "Close gadget should still work after a resize drag";
}

TEST_F(GadToolsGadgetsTest, TabCyclesStringGadgets) {
    /* Test TAB cycling between string gadgets.
     * Per RKRM, TAB moves focus forward to next string gadget, Shift-TAB backward.
     * From the first of three, forward is the second and backward the third. */
    ClickString(STR0_TOP);
    RunCyclesWithVBlank(15, 100000);

    /* Press TAB to cycle to the second */
    PressKey(RAWKEY_TAB, 0);
    RunCyclesWithVBlank(10, 100000);

    /* Type into it, then press Return. */
    TypeString("XYZ\n");
    RunCyclesWithVBlank(40, 200000);
    lxa_click_close_gadget(0);
    std::string output2 = DrainOutputAfterClose();
    EXPECT_NE(output2.find("text 1: XYZWeather at sea\n"), std::string::npos)
        << "TAB should cycle focus from the first to the second text. Output: " << output2;
}

TEST_F(GadToolsGadgetsTest, ShiftTabCyclesBackward) {
    /* From the second of three, backward is the first and forward the third. */
    ClickString(STR1_TOP);
    RunCyclesWithVBlank(15, 100000);

    PressKey(RAWKEY_TAB, IEQUALIFIER_LSHIFT);
    RunCyclesWithVBlank(10, 100000);

    TypeString("ABC\n");
    RunCyclesWithVBlank(40, 200000);
    lxa_click_close_gadget(0);
    std::string output1 = DrainOutputAfterClose();
    EXPECT_NE(output1.find("text 0: ABCRadio Lyngby\n"), std::string::npos)
        << "Shift-TAB should cycle focus from the second to the first text. Output: " << output1;
}

TEST_F(GadToolsGadgetsTest, VanillaKeySliderIncrease) {
    /* IDCMP_VANILLAKEY: 't' makes the level 8 */
    PressKey(RAWKEY_T, 0);
    RunCyclesWithVBlank(30, 100000);
    lxa_click_close_gadget(0);
    std::string output = DrainOutputAfterClose();

    EXPECT_NE(output.find("ready\ntone 8, by key\nclose\n"), std::string::npos) << output;
    EXPECT_TRUE(Written(" 8"));
}

TEST_F(GadToolsGadgetsTest, VanillaKeySliderDecrease) {
    /* IDCMP_VANILLAKEY: 'T' (with Shift) makes it 6 */
    PressKey(RAWKEY_T, IEQUALIFIER_LSHIFT);
    RunCyclesWithVBlank(30, 100000);
    lxa_click_close_gadget(0);
    std::string output = DrainOutputAfterClose();

    EXPECT_NE(output.find("ready\ntone 6, by key\nclose\n"), std::string::npos) << output;
    EXPECT_TRUE(Written(" 6"));
}

TEST_F(GadToolsGadgetsTest, VanillaKeyActivateGadget) {
    /* IDCMP_VANILLAKEY: 'e' makes the third text active, so what is typed then gets there
     * and is no key for the program */
    PressKey(RAWKEY_E, 0);
    RunCyclesWithVBlank(40, 100000);
    TypeString("t\n");
    RunCyclesWithVBlank(40, 100000);
    lxa_click_close_gadget(0);
    std::string output = DrainOutputAfterClose();

    EXPECT_NE(output.find("ready\ntext 2 by key: active\ntext 2: tInger\nclose\n"), std::string::npos) << output;
}

// ============================================================================
// Pixel Tests - verify bevel borders and text labels are rendered
// ============================================================================

class GadToolsGadgetsPixelTest : public LxaUITest {
protected:
    void SetUp() override {
        /* Disable rootless mode for pixel verification */
        config.rootless = false;

        LxaUITest::SetUp();

        ASSERT_EQ(lxa_load_program("SYS:GadToolsGadgets", ""), 0)
            << "Failed to load GadToolsGadgets";
        ASSERT_TRUE(WaitForWindows(1, 5000))
            << "Window did not open within 5 seconds";
        ASSERT_TRUE(GetWindowInfo(0, &window_info))
            << "Could not get window info";

        /* Let task reach event loop and ensure all rendering completes.
         * GadTools creates 6 gadgets; rendering all of them via
         * _render_window_frame() can span multiple VBlank cycles.
         * Use a generous budget so every gadget is fully drawn. */
        RunCyclesWithVBlank(70, 200000);
    }

    void TearDown() override {
        /* Close the window to let the program exit cleanly */
        lxa_click_close_gadget(0);
        RunCyclesWithVBlank(10, 50000);
        lxa_wait_exit(3000);

        LxaUITest::TearDown();
    }
};

TEST_F(GadToolsGadgetsPixelTest, WindowTitleBarRendered) {
    /* Verify the window title bar has non-background pixels */
    int title_content = CountContentPixels(
        window_info.x + 1,
        window_info.y + 1,
        window_info.x + window_info.width - 2,
        window_info.y + TITLE_BAR_HEIGHT - 1,
        PEN_GREY
    );
    EXPECT_GT(title_content, 0)
        << "Title bar should contain non-background pixels";
}

TEST_F(GadToolsGadgetsPixelTest, ButtonBevelBorderRendered) {
    int btn_left = LEFT;
    int btn_top  = BUTTON_TOP;
    int btn_w = BUTTON_WIDTH;
    int btn_h = BUTTON_HEIGHT;

    /* AmigaOS 3.1 button frame: shine top row and left two columns, shadow
     * bottom row and right two columns */
    int shine_count = 0;
    for (int x = btn_left; x < btn_left + btn_w; x++) {
        int pen = ReadPixel(window_info.x + x, window_info.y + btn_top);
        if (pen == PEN_WHITE) shine_count++;
    }
    EXPECT_GT(shine_count, btn_w / 2)
        << "Button top edge should have shine pixels (pen 2), got " << shine_count;

    /* Check left edge of button bevel: should have shine (pen 2) pixels */
    int left_shine = 0;
    for (int y = btn_top; y < btn_top + btn_h; y++) {
        int pen = ReadPixel(window_info.x + btn_left, window_info.y + y);
        if (pen == PEN_WHITE) left_shine++;
    }
    EXPECT_GT(left_shine, btn_h / 2)
        << "Button left edge should have shine pixels (pen 2), got " << left_shine;

    /* Check bottom edge of button bevel: should have shadow (pen 1) pixels */
    int shadow_count = 0;
    for (int x = btn_left; x < btn_left + btn_w; x++) {
        int pen = ReadPixel(window_info.x + x, window_info.y + btn_top + btn_h - 1);
        if (pen == PEN_BLACK) shadow_count++;
    }
    EXPECT_GT(shadow_count, btn_w / 2)
        << "Button bottom edge should have shadow pixels (pen 1), got " << shadow_count;

    /* Check right edge of button bevel: should have shadow (pen 1) pixels */
    int right_shadow = 0;
    for (int y = btn_top; y < btn_top + btn_h; y++) {
        int pen = ReadPixel(window_info.x + btn_left + btn_w - 1, window_info.y + y);
        if (pen == PEN_BLACK) right_shadow++;
    }
    EXPECT_GT(right_shadow, btn_h / 2)
        << "Button right edge should have shadow pixels (pen 1), got " << right_shadow;
}

TEST_F(GadToolsGadgetsPixelTest, StringGadgetBevelBorderRendered) {
    int str1_left = LEFT;
    int str1_top  = STR0_TOP;
    int str1_w = STRING_WIDTH;
    int str1_h = STRING_HEIGHT;

    /* AmigaOS 3.1 ridge: the outer edge is raised (shine top, shadow bottom) */
    int shine_top = 0;
    for (int x = str1_left; x < str1_left + str1_w; x++) {
        int pen = ReadPixel(window_info.x + x, window_info.y + str1_top);
        if (pen == PEN_WHITE) shine_top++;
    }
    EXPECT_GT(shine_top, str1_w / 2)
        << "String gadget top edge should have shine pixels (pen 2, raised ridge), got " << shine_top;

    int shadow_bottom = 0;
    for (int x = str1_left; x < str1_left + str1_w; x++) {
        int pen = ReadPixel(window_info.x + x, window_info.y + str1_top + str1_h - 1);
        if (pen == PEN_BLACK) shadow_bottom++;
    }
    EXPECT_GT(shadow_bottom, str1_w / 2)
        << "String gadget bottom edge should have shadow pixels (pen 1, raised ridge), got " << shadow_bottom;
}

TEST_F(GadToolsGadgetsPixelTest, StringGadgetDoubleBevelRendered) {
    /* STRING_KIND uses the 3.1 FRAME_RIDGE: a raised outer button frame and
     * a recessed inner one at (x+2, y+1, w-4, h-2):
     *   inner top row (y+1) and left column (x+2): shadow
     *   inner bottom row (y+h-2) and right column (x+w-3): shine */
    int str1_left = LEFT;
    int str1_top  = STR0_TOP;
    int str1_w = STRING_WIDTH;
    int str1_h = STRING_HEIGHT;

    int inner_shadow_top = 0;
    for (int x = str1_left + 3; x < str1_left + str1_w - 4; x++) {
        int pen = ReadPixel(window_info.x + x, window_info.y + str1_top + 1);
        if (pen == PEN_BLACK) inner_shadow_top++;
    }
    EXPECT_GT(inner_shadow_top, (str1_w - 8) / 2)
        << "Inner ridge row 1 should have shadow (pen 1) pixels (recessed), got " << inner_shadow_top;

    int inner_shine_bot = 0;
    for (int x = str1_left + 3; x < str1_left + str1_w - 4; x++) {
        int pen = ReadPixel(window_info.x + x, window_info.y + str1_top + str1_h - 2);
        if (pen == PEN_WHITE) inner_shine_bot++;
    }
    EXPECT_GT(inner_shine_bot, (str1_w - 8) / 2)
        << "Inner ridge second-to-last row should have shine (pen 2) pixels, got " << inner_shine_bot;

    int inner_shadow_left = 0;
    for (int y = str1_top + 1; y < str1_top + str1_h - 1; y++) {
        int pen = ReadPixel(window_info.x + str1_left + 2, window_info.y + y);
        if (pen == PEN_BLACK) inner_shadow_left++;
    }
    EXPECT_GT(inner_shadow_left, (str1_h - 2) / 2)
        << "Inner ridge column 2 should have shadow (pen 1) pixels, got " << inner_shadow_left;

    int inner_shine_right = 0;
    for (int y = str1_top + 1; y < str1_top + str1_h - 1; y++) {
        int pen = ReadPixel(window_info.x + str1_left + str1_w - 3, window_info.y + y);
        if (pen == PEN_WHITE) inner_shine_right++;
    }
    EXPECT_GT(inner_shine_right, (str1_h - 2) / 2)
        << "Inner ridge third-to-last column should have shine (pen 2) pixels, got " << inner_shine_right;
}

TEST_F(GadToolsGadgetsPixelTest, StringGadgetTextRendered) {
    /* The text area begins 6 pixels right of the gadget (probe gadtools/strbox). */
    int str1_left = LEFT + 6;                /* 3.1 string area inside the ridge */
    int str1_top  = STR0_TOP + 3;
    int str1_w = STRING_WIDTH - 12;
    int str1_h = STRING_HEIGHT - 6;

    /* Count non-background pixels in the text area */
    int text_pixels = CountContentPixels(
        window_info.x + str1_left,
        window_info.y + str1_top,
        window_info.x + str1_left + str1_w - 1,
        window_info.y + str1_top + str1_h - 1,
        PEN_GREY
    );
    EXPECT_GT(text_pixels, 0)
        << "String gadget text area should contain rendered text pixels";
}

TEST_F(GadToolsGadgetsPixelTest, ButtonLabelRendered) {
    /* PLACETEXT_IN centers the label in the button. Check that the interior of the
     * button has non-background pixels (the text). */
    int btn_left = LEFT;
    int btn_top  = BUTTON_TOP;
    int btn_w = BUTTON_WIDTH;
    int btn_h = BUTTON_HEIGHT;

    /* Check interior pixels — should have text (pen 1) */
    int interior_content = CountContentPixels(
        window_info.x + btn_left + 2,
        window_info.y + btn_top + 2,
        window_info.x + btn_left + btn_w - 3,
        window_info.y + btn_top + btn_h - 3,
        PEN_GREY
    );
    EXPECT_GT(interior_content, 0)
        << "Button interior should contain text label pixels";
}

TEST_F(GadToolsGadgetsPixelTest, SliderKnobVisible) {
    /* AmigaOS 3.1 slider: a raised button frame around the prop container
     * (104, 96) 172x7; the knob is a solid shadow-pen block (level 7 of
     * 0..30). */
    int cont_left = 104, cont_top = SLIDER_TOP + 2, cont_w = 172, cont_h = 7;

    int knob_pixels = 0, first = -1, last = -1;
    for (int x = cont_left; x < cont_left + cont_w; x++) {
        for (int y = cont_top; y < cont_top + cont_h; y++) {
            if (ReadPixel(window_info.x + x, window_info.y + y) == PEN_BLACK) {
                knob_pixels++;
                if (first < 0)
                    first = x;
                last = x;
            }
        }
    }
    EXPECT_GE(knob_pixels, 6 * cont_h)
        << "Slider knob should be a solid shadow-pen block";
    EXPECT_EQ(first, 142) << "where AmigaOS 3.1 has it";
    EXPECT_EQ(last, 147);
}

TEST_F(GadToolsGadgetsPixelTest, SliderBevelBorderRendered) {
    /* The slider's NewGadget box carries a raised button frame */
    int slider_left = LEFT;
    int slider_top  = SLIDER_TOP;
    int slider_w    = SLIDER_WIDTH;
    int slider_h    = SLIDER_HEIGHT;

    int shine_top = 0;
    for (int x = slider_left; x < slider_left + slider_w; x++) {
        int pen = ReadPixel(window_info.x + x, window_info.y + slider_top);
        if (pen == PEN_WHITE) shine_top++;
    }
    EXPECT_GT(shine_top, slider_w / 2)
        << "Slider top edge should have shine pixels (pen 2, raised), got " << shine_top;

    int shadow_bottom = 0;
    for (int x = slider_left; x < slider_left + slider_w; x++) {
        int pen = ReadPixel(window_info.x + x, window_info.y + slider_top + slider_h - 1);
        if (pen == PEN_BLACK) shadow_bottom++;
    }
    EXPECT_GT(shadow_bottom, slider_w / 2)
        << "Slider bottom edge should have shadow pixels (pen 1, raised), got " << shadow_bottom;
}

TEST_F(GadToolsGadgetsPixelTest, UnderscoreLabelRendered) {
    /* GT_Underscore: "_Tone" is displayed as "Tone" left of the slider (AmigaOS 3.1: 8
     * pixels from the NewGadget box) with a line as wide as one letter
     * under the 'T' at text top + 7.  "Sp_eaker" has it under its third letter, and "_Middle"
     * in the button, where it is centered. */
    const struct { const char *name; int x, top, letters, underlined; } labels[] = {
        {"Tone", LEFT - 8 - 4 * 8, SLIDER_TOP + 2, 4, 0},
        {"Speaker", LEFT - 8 - 7 * 8, STR2_TOP + 3, 7, 2},
        {"Middle", LEFT + (BUTTON_WIDTH - 6 * 8) / 2, BUTTON_TOP + 3, 6, 0},
    };

    for (const auto& label : labels) {
        int x = window_info.x + label.x, top = window_info.y + label.top;

        EXPECT_GT(CountContentPixels(x, top, x + label.letters * 8 - 1, top + 6, PEN_GREY), 20)
            << label.name << " should be there";
        for (int letter = 0; letter < label.letters; letter++) {
            int line = CountContentPixels(x + letter * 8, top + 7, x + letter * 8 + 7, top + 7, PEN_GREY);

            if (letter == label.underlined)
                EXPECT_EQ(line, 8) << label.name << ": letter " << letter << " is underlined over its full width";
            else
                EXPECT_LT(line, 8) << label.name << ": letter " << letter << " is not underlined";
        }
    }
}

TEST_F(GadToolsGadgetsPixelTest, SliderLevelValueRendered) {
    int value_x = LEFT + SLIDER_WIDTH + 8;
    int char_top = SLIDER_TOP + 2;
    int char_h = 8;

    int value_content = CountContentPixels(
        window_info.x + value_x,
        window_info.y + char_top,
        window_info.x + value_x + 15,
        window_info.y + char_top + char_h - 1,
        PEN_GREY
    );
    EXPECT_GT(value_content, 4)
        << "Slider level display should contain rendered digits";
}

TEST_F(GadToolsGadgetsPixelTest, SizeGadgetRendered) {
    /* AmigaOS 3.1: the sizing gadget is a SIZEIMAGE (18x10) in the bottom
     * right corner; the window border is widened on the right only. Its
     * glyph is a triangle of shine pixels outlined in shadow. */
    int win_w = window_info.width;
    int win_h = window_info.height;
    int size_area_left = window_info.x + win_w - 16;
    int size_area_top  = window_info.y + win_h - 8;
    int size_area_right = window_info.x + win_w - 3;
    int size_area_bottom = window_info.y + win_h - 3;

    int shine_count = 0, shadow_count = 0;
    for (int x = size_area_left; x <= size_area_right; x++) {
        for (int y = size_area_top; y <= size_area_bottom; y++) {
            int pen = ReadPixel(x, y);
            if (pen == PEN_WHITE) shine_count++;
            else if (pen == PEN_BLACK) shadow_count++;
        }
    }
    EXPECT_GT(shine_count, 3) << "Sizing image should contain shine pixels, got " << shine_count;
    EXPECT_GT(shadow_count, 3) << "Sizing image should contain shadow pixels, got " << shadow_count;
}

TEST_F(GadToolsGadgetsPixelTest, DepthGadgetRendered) {
    /* AmigaOS 3.1 DEPTHIMAGE (24x11, drawn from one pixel left of the
     * gadget): two overlapping window outlines in shadow pen, the front one
     * filled with shine; FILLPEN background in the active window. */
    int depth_left = window_info.x + window_info.width - 23;
    int depth_top = window_info.y;

    int shadow_count = 0, shine_count = 0, fill_count = 0;
    for (int x = depth_left + 1; x < depth_left + 22; x++) {
        for (int y = depth_top + 1; y < depth_top + 10; y++) {
            int pen = ReadPixel(x, y);
            if (pen == PEN_BLACK) shadow_count++;
            else if (pen == PEN_WHITE) shine_count++;
            else if (pen == PEN_BLUE) fill_count++;
        }
    }
    EXPECT_GT(shadow_count, 8) << "Depth image should have shadow outlines";
    EXPECT_GT(shine_count, 2) << "Depth image front window should be filled with shine";
    EXPECT_GT(fill_count, 2) << "Depth image background is FILLPEN in the active window";
}

// Phase 138: ensure size-gadget chrome is re-rendered after a resize event.
TEST_F(GadToolsGadgetsPixelTest, ResizeKeepsSizeGadgetBordersClean) {
    constexpr int size_gadget_w = 18;
    constexpr int size_gadget_h = 10;
    int orig_w = window_info.width;
    int orig_h = window_info.height;

    int start_x = window_info.x + orig_w - (size_gadget_w / 2);
    int start_y = window_info.y + orig_h - (size_gadget_h / 2);
    /* AmigaOS 3.1: without WA_MaxWidth/WA_MaxHeight the maximum size is the
     * initial size, so the window can only shrink by mouse sizing */
    int end_x = start_x - 36;
    int end_y = start_y - 20;
    int expected_w = orig_w - 36;
    int expected_h = orig_h - 20;

    ASSERT_TRUE(lxa_inject_drag(start_x, start_y, end_x, end_y, LXA_MOUSE_LEFT, 5));

    /* Wait for the window to reach the final resized dimensions.
     * The drag injects 5 interpolation steps; the last step may still be
     * pending in the Amiga input queue when lxa_inject_drag returns. */
    bool resized = false;
    for (int i = 0; i < 300; i++) {
        lxa_trigger_vblank();
        lxa_run_cycles(100000);
        if (GetWindowInfo(0, &window_info) &&
            window_info.width == expected_w && window_info.height == expected_h) {
            resized = true;
            break;
        }
    }
    /* Give extra time for the frame to render after the final SizeWindow.
     * SizeWindow updates Window->Width/Height BEFORE _render_window_frame
     * runs, so seeing the final dimensions is not proof of rendering
     * completion. Wait until the size-gadget area actually receives
     * non-background pixels (proof that _render_gadget for GTYP_SIZING
     * has executed). */
    int settle_size_content = 0;
    for (int i = 0; i < 200; i++) {
        lxa_trigger_vblank();
        lxa_run_cycles(100000);
        lxa_flush_display();
        settle_size_content = CountContentPixels(
            window_info.x + expected_w - 16,
            window_info.y + expected_h - 8,
            window_info.x + expected_w - 3,
            window_info.y + expected_h - 3,
            PEN_GREY
        );
        if (settle_size_content > 3) break;
    }
    lxa_flush_display();

    ASSERT_TRUE(resized)
        << "Window should reach expected size " << expected_w << "x" << expected_h
        << " but is " << window_info.width << "x" << window_info.height;

    ASSERT_TRUE(GetWindowInfo(0, &window_info))
        << "Window info should be available after resizing";

    /* AmigaOS 3.1: the right border of the active window is FILLPEN between
     * its inner shine line and the outer shadow line; it must be uniform
     * (no stale gadget pixels) after resizing */
    int right_border_left = window_info.x + window_info.width - 17;
    int right_border_top = window_info.y + TITLE_BAR_HEIGHT + 2;
    int right_border_bottom = window_info.y + window_info.height - size_gadget_h - 2;
    int right_border_content = CountContentPixels(
        right_border_left,
        right_border_top,
        window_info.x + window_info.width - 2,
        right_border_bottom,
        PEN_BLUE
    );
    EXPECT_EQ(right_border_content, 0)
        << "Right resize border should be uniform FILLPEN instead of leaving stale gadget pixels";

    /* the window contents below the gadgets are background */
    int bottom_area_top = window_info.y + window_info.height - size_gadget_h;
    int bottom_area_content = CountContentPixels(
        window_info.x + 4,
        bottom_area_top,
        window_info.x + window_info.width - 20,
        window_info.y + window_info.height - 3,
        PEN_GREY
    );
    EXPECT_EQ(bottom_area_content, 0)
        << "The area above the bottom border should stay clean during resize redraws";

    int size_content = CountContentPixels(
        window_info.x + window_info.width - 16,
        window_info.y + window_info.height - 8,
        window_info.x + window_info.width - 3,
        window_info.y + window_info.height - 3,
        PEN_GREY
    );
    EXPECT_GT(size_content, 3)
        << "Size gadget area should still contain rendered pixels after resizing";
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
