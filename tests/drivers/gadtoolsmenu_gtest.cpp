/**
 * gadtoolsmenu_gtest.cpp - menus made by gadtools.library
 *
 * GadToolsMenu (samples/intuition) has the menus "Map" (Load..., Keep, a line,
 * Turn with the sub-items Left, Right and Around, a line, Put Away...) and
 * "Mark".  It prints what is picked, and Put Away... ends it.
 */

#include "lxa_test.h"

#include <vector>

using namespace lxa::testing;

class GadToolsMenuTest : public LxaUITest {
protected:
    void SetUp() override {
        LxaUITest::SetUp();
        
        // Load the GadToolsMenu program
        ASSERT_EQ(lxa_load_program("SYS:GadToolsMenu", ""), 0) 
            << "Failed to load GadToolsMenu";
        
        // Wait for window to open
        ASSERT_TRUE(WaitForWindows(1, 5000)) 
            << "Window did not open within 5 seconds";
        
        // Get window information
        ASSERT_TRUE(GetWindowInfo(0, &window_info)) 
            << "Could not get window info";
        
        // Let task reach Wait()
        WaitForEventLoop(100, 10000);
        ClearOutput();
    }
};

class GadToolsMenuPixelTest : public LxaUITest {
protected:
    /* The drop-down of "Map" on the screen: 5..142 x 10..59, an item 7..140.
     * Keep is at y 20..28, the first line at 29..34, Turn at 35..43; the
     * sub-menu is at 104..162 x 33..61, Left at y 34..42, Right at 43..51. */
    static constexpr int kMenuRight = 142;
    static constexpr int kTurnX = 30, kTurnY = 39;
    static constexpr int kKeepY = 24;
    static constexpr int kLeftX = 130, kLeftY = 38;
    static constexpr int kRightX = 130, kRightY = 47;
    /* the part of the sub-menu that lies beside the drop-down, and more around it */
    static constexpr int kBesideX1 = kMenuRight + 1, kBesideY1 = 20, kBesideX2 = 220, kBesideY2 = 75;

    int CountChangedPixels(int x1, int y1, int x2, int y2,
                           const std::vector<int>& before) {
        lxa_flush_display();
        int changed = 0;
        int index = 0;

        for (int y = y1; y <= y2; ++y) {
            for (int x = x1; x <= x2; ++x, ++index) {
                if (ReadPixel(x, y) != before[index])
                    changed++;
            }
        }

        return changed;
    }

    std::vector<int> CapturePixels(int x1, int y1, int x2, int y2) {
        lxa_flush_display();
        std::vector<int> pixels;

        pixels.reserve((x2 - x1 + 1) * (y2 - y1 + 1));
        for (int y = y1; y <= y2; ++y) {
            for (int x = x1; x <= x2; ++x)
                pixels.push_back(ReadPixel(x, y));
        }

        return pixels;
    }

    bool OpenMapMenu() {
        int menu_bar_x = 30;
        int menu_bar_y = 5;
        int dropdown_before = CountContentPixels(0, 12, 120, 60, 0);

        for (int attempt = 0; attempt < 20; ++attempt) {
            lxa_inject_mouse(menu_bar_x, menu_bar_y, LXA_MOUSE_RIGHT, LXA_EVENT_MOUSEBUTTON);
            lxa_inject_mouse(menu_bar_x, menu_bar_y, LXA_MOUSE_RIGHT, LXA_EVENT_MOUSEMOVE);
            /* Phase 133: compose+blit menu render path needs more cycles
             * than direct render.  Use a generous budget to let the
             * dropdown paint fully before we poll its pixel count. */
            RunCyclesWithVBlank(50, 100000);
            lxa_flush_display();

            if (CountContentPixels(0, 12, 120, 60, 0) > dropdown_before + 20)
                return true;

            lxa_inject_mouse(menu_bar_x, menu_bar_y, 0, LXA_EVENT_MOUSEBUTTON);
            RunCyclesWithVBlank(10, 100000);
            lxa_flush_display();
            RunCyclesWithVBlank(10, 100000);
        }

        return false;
    }

    void MoveMenuPointer(int x, int y) {
        lxa_inject_mouse(x, y, LXA_MOUSE_RIGHT, LXA_EVENT_MOUSEMOVE);
        RunCyclesWithVBlank(30, 100000);
        lxa_flush_display();
    }

    void CloseMapMenu() {
        lxa_inject_mouse(30, 5, 0, LXA_EVENT_MOUSEBUTTON);
        RunCyclesWithVBlank(20, 100000);
    }

    void SetUp() override {
        config.rootless = false;

        LxaUITest::SetUp();

        ASSERT_EQ(lxa_load_program("SYS:GadToolsMenu", ""), 0)
            << "Failed to load GadToolsMenu";

        ASSERT_TRUE(WaitForWindows(1, 5000))
            << "Window did not open within 5 seconds";

        ASSERT_TRUE(GetWindowInfo(0, &window_info))
            << "Could not get window info";

        WaitForEventLoop(100, 10000);

        int title_pixels = 0;
        for (int attempt = 0; attempt < 20; ++attempt) {
            RunCyclesWithVBlank(10, 100000);
            lxa_flush_display();
            title_pixels = CountContentPixels(0, 0, 120, 10, 0);
            if (title_pixels > 20)
                break;
        }

        ASSERT_GT(title_pixels, 20)
            << "Expected GadToolsMenu menu titles to be visible before interaction";
    }
};

TEST_F(GadToolsMenuTest, WindowOpens) {
    EXPECT_EQ(window_info.width, 380) << "Window width should be 380";
    EXPECT_EQ(window_info.height, 90) << "Window height should be 90";
}

TEST_F(GadToolsMenuTest, CloseGadget) {
    // Click close gadget
    int close_x = window_info.x + 10;
    int close_y = window_info.y + 5;
    
    Click(close_x, close_y);
    
    // Process event
    RunCyclesWithVBlank(20, 50000);
    
    // Wait for exit
    bool exited = lxa_wait_exit(5000);
    EXPECT_TRUE(exited) << "Program should exit cleanly via close gadget";
}

TEST_F(GadToolsMenuPixelTest, SeparatorStaysInsideMenuBounds) {
    lxa_flush_display();

    /* the first line is drawn in the middle of its 6 lines of pixels */
    const int line_y1 = 31, line_y2 = 32;
    std::vector<int> leak_before = CapturePixels(kMenuRight + 1, line_y1, kMenuRight + 13, line_y2);

    ASSERT_TRUE(OpenMapMenu()) << "Expected the Map menu's drop-down to open";

    const int ground = ReadPixel(kTurnX, line_y1 - 2);
    int drawn = 0;

    for (int y = line_y1; y <= line_y2; ++y)
        for (int x = 10; x <= 138; ++x)
            if (ReadPixel(x, y) != ground)
                drawn++;

    EXPECT_GT(drawn, 30) << "Expected the line to be drawn on the menu's ground";
    EXPECT_EQ(CountChangedPixels(kMenuRight + 1, line_y1, kMenuRight + 13, line_y2, leak_before), 0)
        << "The line must end inside the menu";

    CloseMapMenu();
}

TEST_F(GadToolsMenuPixelTest, TurnItemShowsSubmenuIndicator) {
    lxa_flush_display();

    /* where the items with a key have its letter */
    const int indicator_x1 = 131, indicator_x2 = 138, indicator_y1 = 36, indicator_y2 = 43;
    std::vector<int> beside_before;
    int drawn = 0;

    ASSERT_TRUE(OpenMapMenu()) << "Expected the Map menu's drop-down to open";

    beside_before = CapturePixels(kBesideX1, kBesideY1, kBesideX2, kBesideY2);

    const int ground = ReadPixel(indicator_x1 - 10, kTurnY);
    for (int y = indicator_y1; y <= indicator_y2; ++y)
        for (int x = indicator_x1; x <= indicator_x2; ++x)
            if (ReadPixel(x, y) != ground)
                drawn++;

    EXPECT_GT(drawn, 6)
        << "Expected the Turn item to show a submenu indicator near the right margin";

    MoveMenuPointer(kTurnX, kTurnY);

    EXPECT_GT(CountChangedPixels(kBesideX1, kBesideY1, kBesideX2, kBesideY2, beside_before), 60)
        << "Expected the Turn submenu to render to the right of the main menu";

    CloseMapMenu();
}

TEST_F(GadToolsMenuPixelTest, HoverRedrawReturnsToSamePixels) {
    ASSERT_TRUE(OpenMapMenu()) << "Expected the Map menu's drop-down to open";

    std::vector<int> beside_before = CapturePixels(kBesideX1, kBesideY1, kBesideX2, kBesideY2);

    MoveMenuPointer(kTurnX, kTurnY);
    EXPECT_GT(CountChangedPixels(kBesideX1, kBesideY1, kBesideX2, kBesideY2, beside_before), 60)
        << "Expected the Turn submenu to be visible before leaving the hover state";

    /* another item: the submenu goes, and what was under it comes back */
    MoveMenuPointer(kTurnX, kKeepY);
    EXPECT_EQ(CountChangedPixels(kBesideX1, kBesideY1, kBesideX2, kBesideY2, beside_before), 0)
        << "Expected nothing to be left of the submenu";

    CloseMapMenu();
}

// Re-enabled in Phase 139 (v0.9.21): the original hang was rooted in the
// menu compose/blit ordering issues fixed by Phases 132 (SMART_REFRESH backing
// store) and 133 (persistent menu compose BitMap). Verified stable across 5
// consecutive runs of the full GadToolsMenuPixelTest suite (~12s for this test
// case standalone, ~94s for all 6 tests in the driver).
TEST_F(GadToolsMenuPixelTest, SubmenuHoverDoesNotCorruptLowerMainItems) {
    /* left of the submenu, below Turn: the second line and Put Away... */
    const int lower_x1 = 5, lower_y1 = 45, lower_x2 = 103, lower_y2 = 59;

    ASSERT_TRUE(OpenMapMenu()) << "Expected the Map menu's drop-down to open";

    std::vector<int> lower_before = CapturePixels(lower_x1, lower_y1, lower_x2, lower_y2);

    MoveMenuPointer(kTurnX, kTurnY);
    MoveMenuPointer(kLeftX, kLeftY);
    std::vector<int> beside_before = CapturePixels(kBesideX1, kBesideY1, kBesideX2, kBesideY2);

    MoveMenuPointer(kRightX, kRightY);

    EXPECT_GT(CountChangedPixels(kBesideX1, kBesideY1, kBesideX2, kBesideY2, beside_before), 10)
        << "Expected submenu hover changes to update the submenu highlight";
    EXPECT_EQ(CountChangedPixels(lower_x1, lower_y1, lower_x2, lower_y2, lower_before), 0)
        << "Expected the items below Turn to stay as they were";

    CloseMapMenu();
}

/* ===================================================================== */
/* Phase 204: menu selection by path, non-atomic drag, qualifier state     */
/* ===================================================================== */

TEST_F(GadToolsMenuPixelTest, FindMenuPathResolvesItemsAndSubItems) {
    int m = -9, i = -9, k = -9;

    ASSERT_TRUE(lxa_find_menu_path(0, "Map/Put Away", &m, &i, &k));
    EXPECT_EQ(m, 0);
    EXPECT_EQ(i, 5) << "bar labels count as items: Load, Keep, ---, Turn, ---, Put Away";
    EXPECT_EQ(k, -1);

    ASSERT_TRUE(lxa_find_menu_path(0, "map/turn/RIGHT", &m, &i, &k))
        << "matching is case-insensitive";
    EXPECT_EQ(m, 0);
    EXPECT_EQ(i, 3);
    EXPECT_EQ(k, 1);

    ASSERT_TRUE(lxa_find_menu_path(0, "Mark/Inverse", &m, &i, &k));
    EXPECT_EQ(m, 1);
    EXPECT_EQ(i, 2) << "Everything, ---, Inverse";

    EXPECT_TRUE(lxa_find_menu_path(0, "Map/Load", &m, &i, &k))
        << "a trailing ellipsis is optional";
    EXPECT_FALSE(lxa_find_menu_path(0, "Map/Nonexistent", &m, &i, &k));
    EXPECT_FALSE(lxa_find_menu_path(0, "Nope/Load...", &m, &i, &k));
    EXPECT_FALSE(lxa_find_menu_path(0, "Map", &m, &i, &k));
}

TEST_F(GadToolsMenuPixelTest, MenuRectsFollowIntuitionLayout) {
    int tx, ty, tw, th, ix, iy, iw, ih, sx, sy, sw, sh;

    ASSERT_TRUE(lxa_get_menu_rect(0, 0, -1, -1, &tx, &ty, &tw, &th));
    ASSERT_TRUE(lxa_get_menu_rect(0, 0, 3, -1, &ix, &iy, &iw, &ih));
    ASSERT_TRUE(lxa_get_menu_rect(0, 0, 3, 1, &sx, &sy, &sw, &sh));

    EXPECT_EQ(ty, 0);
    EXPECT_GT(th, 8) << "title box spans the screen bar";
    EXPECT_GE(iy, th) << "items start below the screen bar";
    EXPECT_GE(ix, tx) << "the drop-down starts at the menu title";
    /* AmigaOS 3.1: sub-items are placed relative to their parent item and
     * GadTools lets the sub-menu overlap the parent's last quarter */
    EXPECT_GT(sx, ix + iw / 2) << "sub-items open to the right of their parent";
    EXPECT_GT(sy, iy - 1);
    EXPECT_FALSE(lxa_get_menu_rect(0, 0, 99, -1, &ix, &iy, &iw, &ih));
}

TEST_F(GadToolsMenuPixelTest, SelectMenuPathPutAwayExitsProgram) {
    ASSERT_TRUE(lxa_select_menu_path(0, "Map/Put Away..."));
    EXPECT_TRUE(lxa_wait_exit(2000))
        << "selecting Map/Put Away... must end the program (MENUPICK 0/5)";
    EXPECT_NE(GetOutput().find("picked menu 0, item 5, sub-item 31\n"), std::string::npos) << GetOutput();
}

TEST_F(GadToolsMenuPixelTest, SelectSubItemKeepsProgramRunning) {
    lxa_flush_display();
    const int before = CountContentPixels(0, 12, 220, 75, 0);
    ASSERT_TRUE(lxa_select_menu_path(0, "Map/Turn/Left"));
    RunFrames(10);
    EXPECT_TRUE(lxa_is_running()) << "Turn/Left is not Put Away...";
    EXPECT_NE(GetOutput().find("picked menu 0, item 3, sub-item 0\n"), std::string::npos) << GetOutput();
    lxa_flush_display();
    EXPECT_EQ(CountContentPixels(0, 12, 220, 75, 0), before)
        << "menus are closed again after the selection";
}

TEST_F(GadToolsMenuPixelTest, MenuPixelStateDuringDrag) {
    int tx, ty, tw, th, ix, iy, iw, ih;
    ASSERT_TRUE(lxa_get_menu_rect(0, 0, -1, -1, &tx, &ty, &tw, &th));
    ASSERT_TRUE(lxa_get_menu_rect(0, 0, 3, -1, &ix, &iy, &iw, &ih));

    lxa_flush_display();
    const int closed = CountContentPixels(0, 12, 220, 75, 0);

    /* press on the title: the drop-down opens at once and stays open
     * while the button is held */
    ASSERT_TRUE(lxa_inject_drag_begin(tx + tw / 2, ty + th / 2, LXA_MOUSE_RIGHT));
    lxa_flush_display();
    const int dropdown = CountContentPixels(0, 12, 220, 75, 0);
    EXPECT_GT(dropdown, closed + 100) << "drop-down visible right after the press";
    EXPECT_NE(lxa_get_qualifier_state() & 0x2000, 0)
        << "IEQUALIFIER_RBUTTON set while the right button is held";

    /* hover Turn: its sub-menu appears to the right of the drop-down */
    int sx, sy, sw, sh;
    ASSERT_TRUE(lxa_get_menu_rect(0, 0, 3, 0, &sx, &sy, &sw, &sh));
    /* The sub-menu overlaps its parent drop-down (GadTools places it at
     * parent width - width/4, as on AmigaOS), so compare pixels instead
     * of counting non-background ones. */
    auto read_rect = [&]() {
        std::vector<int> px;
        lxa_flush_display();
        for (int y = sy; y <= sy + sh; y++)
            for (int x = sx; x <= sx + sw; x++) {
                int pen = -1;
                lxa_read_pixel(x, y, &pen);
                px.push_back(pen);
            }
        return px;
    };
    const std::vector<int> sub_before = read_rect();
    ASSERT_TRUE(lxa_inject_drag_step(ix + iw / 2, iy + ih / 2));
    const std::vector<int> sub_after_px = read_rect();
    int sub_changed = 0;
    for (size_t k = 0; k < sub_before.size(); k++)
        if (sub_before[k] != sub_after_px[k])
            sub_changed++;
    EXPECT_GT(sub_changed, 20) << "sub-menu drawn while hovering Turn";

    /* release on the bar: nothing selected, menus close */
    ASSERT_TRUE(lxa_inject_drag_end(tx + tw / 2, ty + th / 2));
    RunFrames(5);
    lxa_flush_display();
    EXPECT_LE(CountContentPixels(0, 12, 220, 75, 0), closed + 20);
    EXPECT_EQ(lxa_get_qualifier_state() & 0x2000, 0) << "button released";
    EXPECT_TRUE(lxa_is_running());
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
