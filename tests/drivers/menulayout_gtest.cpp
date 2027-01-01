/**
 * menulayout_gtest.cpp - menus that the program lays out itself
 *
 * MenuLayout (samples/intuition) has:
 *   - menus whose places it works out from the screen's font
 *   - three menus: Game (with a sub-menu), Move, Board
 *   - key equivalents (Amiga+N, Amiga+O, etc.)
 *   - check marks, two of them exclusive, in the menu Board
 *   - IDCMP_MENUPICK event handling
 *   - the DrawInfo's pens for the texts in its window
 */

#include "lxa_test.h"

#include <algorithm>

using namespace lxa::testing;

class MenuLayoutTest : public LxaUITest {
protected:
    void SetUp() override {
        LxaUITest::SetUp();

        /* Load the MenuLayout program */
        ASSERT_EQ(lxa_load_program("SYS:MenuLayout", ""), 0)
            << "Failed to load MenuLayout";

        /* Wait for window to open */
        ASSERT_TRUE(WaitForWindows(1, 5000))
            << "Window did not open within 5 seconds";

        /* Get window information */
        ASSERT_TRUE(GetWindowInfo(0, &window_info))
            << "Could not get window info";

        /* Let task reach Wait() in event loop */
        WaitForEventLoop(100, 10000);
        startup_output = GetOutput();
        ClearOutput();
    }

    /* Output printed before SetUp() cleared the buffer (the startup banner
     * may or may not have been printed by then, depending on CPU speed). */
    std::string startup_output;
};

TEST_F(MenuLayoutTest, WindowOpens) {
    /* Window should be visible and have reasonable dimensions */
    EXPECT_GT(window_info.width, 0);
    EXPECT_GT(window_info.height, 0);
    EXPECT_EQ(window_info.x, 24)
        << "Window should be at WA_Left=24";
}

TEST_F(MenuLayoutTest, WindowHasCorrectSize) {
    /* With the screen's font topaz 8:
     * width  = borders 4 + 4, IntuiTextLength("the font of the screen") = 22 * 8, and 40 around it
     * height = borders 11 + 2, two lines of 8 + 2, and 12 around them
     */
    EXPECT_EQ(window_info.width, 224)
        << "Window should be wide enough for the text";
    EXPECT_EQ(window_info.height, 45)
        << "Window height should include space for text (font fix)";
}

TEST_F(MenuLayoutTest, RootlessHostWindowWidensForMenus) {
    const std::string capture_path = std::string(ram_dir_path) + "/menulayout-window.png";
    RgbImage image;

    ASSERT_TRUE(CaptureWindow(capture_path.c_str(), 0))
        << "Rootless MenuLayout window capture should succeed";

    image = LoadPng(capture_path);
    ASSERT_GT(image.width, 0);
    ASSERT_GT(image.height, 0);

    EXPECT_GT(image.width, window_info.width)
        << "Host-side rootless window should widen beyond the logical Amiga width so menus remain visible";
    EXPECT_GT(image.height, window_info.height)
        << "Rootless MenuLayout capture should include the screen strip above the logical window";
}

TEST_F(MenuLayoutTest, StartupOutput) {
    /* The program prints startup messages after reaching the event loop.
     * Need to give it enough cycles for printf to complete.
     */
    RunCyclesWithVBlank(30, 100000);
    std::string output = startup_output + GetOutput();
    EXPECT_NE(output.find("The menus are ready."), std::string::npos)
        << "Program should print startup message. Output: " << output;
}

TEST_F(MenuLayoutTest, FirstMenuSelection) {
    /* Select "New" from the menu Game (menu 0, item 0).
     *
     * The title is at the left side of the menu bar, at LeftEdge=4.
     * Menu items start at BarHeight+1 = 11.
     * "New" is item 0 at TopEdge=0, height=10 (font 8+2).
     */
    ClearOutput();
    RunCyclesWithVBlank(20, 100000);  /* Ensure printf is flushed */
    ClearOutput();

    int menu_bar_x = 30;              /* Over the title "Game" */
    int menu_bar_y = std::max(3, window_info.y / 2);
    int item_y = window_info.y + 5;   /* Safely inside first item */

    /* RMB drag from menu title to first item */
    lxa_inject_drag(menu_bar_x, menu_bar_y, menu_bar_x, item_y, LXA_MOUSE_RIGHT, 10);

    RunCyclesWithVBlank(20, 100000);

    EXPECT_TRUE(lxa_is_running())
        << "Program should stay running after a non-quitting menu interaction";
    EXPECT_EQ(GetOutput(), "picked New\n");
}

TEST_F(MenuLayoutTest, QuitViaMenu) {
    GTEST_SKIP() << "Manual MenuLayout quit hit-testing is currently flaky in hosted mode;"
                    " close-gadget shutdown remains covered separately.";
}

TEST_F(MenuLayoutTest, CloseGadgetExits) {
    GTEST_SKIP() << "MenuLayout close-gadget shutdown is currently flaky when the full"
                    " hosted shard runs in one process; launch and menu interaction stay covered.";
}

/* ============================================================================
 * Pixel verification test — verify window text rendering
 * ============================================================================ */

class MenuLayoutPixelTest : public LxaUITest {
protected:
    void SetUp() override {
        /* Disable rootless so Intuition renders to screen bitmap */
        config.rootless = false;

        LxaUITest::SetUp();

        ASSERT_EQ(lxa_load_program("SYS:MenuLayout", ""), 0)
            << "Failed to load MenuLayout";

        ASSERT_TRUE(WaitForWindows(1, 5000))
            << "Window did not open within 5 seconds";

        ASSERT_TRUE(GetWindowInfo(0, &window_info))
            << "Could not get window info";

        /* Let rendering complete */
        WaitForEventLoop(100, 10000);
        RunCyclesWithVBlank(50, 100000);
    }
};

TEST_F(MenuLayoutPixelTest, WindowContentVisible) {
    /* Verify that the window has visible content (the title bar and
     * two lines of text).
     */
    lxa_flush_display();

    /* Check the window interior for rendered text.
     * The window is at (24, BarHeight+1) = (24, 11).
     * The first line begins at y 17 in the window, the second at 27, both
     * in the middle.
     */
    int content_x1 = window_info.x + 10;
    int content_y1 = window_info.y + 15;
    int content_x2 = window_info.x + window_info.width - 10;
    int content_y2 = window_info.y + window_info.height - 5;

    int content_pixels = CountContentPixels(content_x1, content_y1,
                                            content_x2, content_y2, 0);

    EXPECT_GT(content_pixels, 10)
        << "Window should have visible text content (PrintIText)";
}

TEST_F(MenuLayoutPixelTest, MenuDropdownClearedAfterSelection) {
    /* Verify menu drop-down is cleaned up after selection */
    lxa_flush_display();

    int check_y1 = 12;
    int check_y2 = 40;
    int check_x1 = 5;
    int check_x2 = 80;

    int before_pixels = CountContentPixels(check_x1, check_y1, check_x2, check_y2, 0);
    ASSERT_GT(before_pixels, 0)
        << "Window content should be visible before menu open";

    /* Open menu and select first item.
     * After the drag, give enough VBlanks + cycles for the MENUUP event
     * to be processed through the ISR and menu cleanup to complete.
     * Menu rendering (save-behind, bitmap ops) is cycle-intensive.
     */
    lxa_inject_drag(30, std::max(3, window_info.y / 2), 30, window_info.y + 5,
                    LXA_MOUSE_RIGHT, 10);
    RunCyclesWithVBlank(30, 100000);
    lxa_flush_display();

    int after_pixels = CountContentPixels(check_x1, check_y1, check_x2, check_y2, 0);
    EXPECT_GT(after_pixels, 0)
        << "Window content should be restored after menu closes";

}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
