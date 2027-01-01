/**
 * updatestrgad_gtest.cpp - Google Test version of UpdateStrGad test
 *
 * Tests string gadget rendering and interaction.
 *
 * samples/intuition/updatestrgad.c:
 *   - Window: 310x64 with a close gadget
 *   - String gadget: at (36, 32), 230x10, GACT_STRINGCENTER
 *   - Border: a frame of 238x16 around it, from (-4, -3)
 *   - IDCMP_ACTIVEWINDOW: the text changes from "nobody" to "who is there?" and the gadget
 *     becomes active; IDCMP_GADGETUP: what was entered is shown in capitals
 */

#include "lxa_test.h"

using namespace lxa::testing;

// ============================================================================
// Pixel verification tests (non-rootless mode)
//
// Verify that string gadget contents (its text) are rendered to the screen.
// Uses non-rootless mode so Intuition draws everything to the screen bitmap.
// ============================================================================

// String gadget constants from updatestrgad.c
static const int STRGAD_LEFT = 36;
static const int STRGAD_TOP = 32;
static const int STRGAD_WIDTH = 230;
static const int STRGAD_HEIGHT = 10;
static const int PEN_BLACK = 1;
static const int PEN_GREY = 0;

class UpdateStrGadPixelTest : public LxaUITest {
protected:
    void SetUp() override {
        // Disable rootless mode so Intuition renders window frames
        // and gadget contents to the screen bitmap
        config.rootless = false;
        
        LxaUITest::SetUp();
        
        ASSERT_EQ(lxa_load_program("SYS:UpdateStrGad", ""), 0)
            << "Failed to load UpdateStrGad";
        
        ASSERT_TRUE(WaitForWindows(1, 5000))
            << "Window did not open within 5 seconds";
        
        ASSERT_TRUE(GetWindowInfo(0, &window_info))
            << "Could not get window info";
        
        // Let task reach WaitPort() and allow rendering to complete
        WaitForEventLoop(100, 10000);
        
        // Extra VBlanks to ensure rendering + planar->chunky conversion
        RunCyclesWithVBlank(50, 100000);
    }
};

TEST_F(UpdateStrGadPixelTest, StringGadgetBorderRendered) {
    int left = window_info.x + STRGAD_LEFT - 4, top = window_info.y + STRGAD_TOP - 3;
    int right = left + STRGAD_WIDTH + 7, bottom = top + STRGAD_HEIGHT + 5;
    int missing = 0;

    for (int x = left; x <= right; x++)
        missing += (ReadPixel(x, top) != PEN_BLACK) + (ReadPixel(x, bottom) != PEN_BLACK);
    EXPECT_EQ(missing, 0) << "pixels missing in the lines above and below the text";

    missing = 0;
    for (int y = top; y <= bottom; y++)
        missing += (ReadPixel(left, y) != PEN_BLACK) + (ReadPixel(right, y) != PEN_BLACK);
    EXPECT_EQ(missing, 0) << "pixels missing in the lines at the sides";
}

TEST_F(UpdateStrGadPixelTest, StringGadgetTextRendered) {
    // The sample activates the gadget on window activation and changes its
    // text to "who is there?". The text area should contain visible pixels.
    
    // Scan the entire gadget interior for non-background (non-pen-0) pixels
    int text_pixels = CountContentPixels(
        window_info.x + STRGAD_LEFT,
        window_info.y + STRGAD_TOP,
        window_info.x + STRGAD_LEFT + STRGAD_WIDTH - 1,
        window_info.y + STRGAD_TOP + STRGAD_HEIGHT - 1,
        PEN_GREY
    );
    
    EXPECT_GT(text_pixels, 20)
        << "String gadget should have rendered text inside gadget area "
        << "(found " << text_pixels << " non-background pixels)";
}

TEST_F(UpdateStrGadPixelTest, StringGadgetTextCentered) {
    // With GACT_STRINGCENTER the new text is centered, too: 13 letters, 104 pixels
    
    // Count text pixels in the center region
    int center_x = STRGAD_LEFT + (STRGAD_WIDTH / 2) - 56;
    int center_pixels = CountContentPixels(
        window_info.x + center_x,
        window_info.y + STRGAD_TOP,
        window_info.x + center_x + 111,
        window_info.y + STRGAD_TOP + STRGAD_HEIGHT - 1,
        PEN_GREY
    );
    
    // Count pixels left of it (should be empty if centered)
    int left_pixels = CountContentPixels(
        window_info.x + STRGAD_LEFT,
        window_info.y + STRGAD_TOP,
        window_info.x + center_x - 1,
        window_info.y + STRGAD_TOP + STRGAD_HEIGHT - 1,
        PEN_GREY
    );
    
    // Count pixels right of it (should be empty if centered)
    int right_pixels = CountContentPixels(
        window_info.x + center_x + 112,
        window_info.y + STRGAD_TOP,
        window_info.x + STRGAD_LEFT + STRGAD_WIDTH - 1,
        window_info.y + STRGAD_TOP + STRGAD_HEIGHT - 1,
        PEN_GREY
    );
    
    EXPECT_GT(center_pixels, 8)
        << "Center region should contain text pixels (got " << center_pixels << ")";
    EXPECT_EQ(left_pixels, 0) << "nothing left of a centered text";
    EXPECT_EQ(right_pixels, 0) << "nothing right of a centered text";
}

// ============================================================================
// Interactive tests (rootless mode - default)
//
// These tests verify string gadget keyboard interaction.
// ============================================================================

class UpdateStrGadTest : public LxaUITest {
protected:
    std::vector<std::string> written;       // in the gadget and elsewhere

    bool Written(const char *text) {
        return std::find(written.begin(), written.end(), text) != written.end();
    }

    void TearDown() override {
        lxa_clear_text_hook();
        LxaUITest::TearDown();
    }

    void SetUp() override {
        LxaUITest::SetUp();
        lxa_set_text_hook([](const char *s, int n, int, int, void *ud) {
            ((std::vector<std::string>*)ud)->push_back(std::string(s, n));
        }, &written);
        
        ASSERT_EQ(lxa_load_program("SYS:UpdateStrGad", ""), 0);
        ASSERT_TRUE(WaitForWindows(1, 5000));
        ASSERT_TRUE(GetWindowInfo(0, &window_info));
        
        // Let task reach WaitPort() - CRITICAL for event handling
        WaitForEventLoop(100, 10000);

        bool saw_activation = false;
        for (int i = 0; i < 20; i++) {
            RunCyclesWithVBlank(2, 50000);

            if (GetOutput().find("active, the gadget too: yes") != std::string::npos) {
                saw_activation = true;
                break;
            }
        }

        ASSERT_TRUE(saw_activation) << "UpdateStrGad did not process IDCMP_ACTIVEWINDOW";

        Click(window_info.x + STRGAD_LEFT + (STRGAD_WIDTH / 2),
              window_info.y + STRGAD_TOP + (STRGAD_HEIGHT / 2));
        RunCyclesWithVBlank(20, 50000);
    }
};

TEST_F(UpdateStrGadTest, ChangesItsTextWhenActivatedAndWhenEntered) {
    EXPECT_TRUE(Written("nobody")) << "the text the window opens with";
    EXPECT_TRUE(Written("who is there?")) << "the text from IDCMP_ACTIVEWINDOW";

    EXPECT_FALSE(lxa_wait_exit(250))
        << "Sample should stay interactive after auto-activation";

    /* what is typed gets into the new text, and the program's answer into the gadget */
    PressKey(0x32, 0x0080);             /* right Amiga and X empty it */
    RunCyclesWithVBlank(10, 50000);
    TypeString("anna\n");
    RunCyclesWithVBlank(40, 50000);
    EXPECT_NE(GetOutput().find("entered 'anna', shown 'ANNA'\n"), std::string::npos) << GetOutput();
    EXPECT_TRUE(Written("ANNA")) << "the text from IDCMP_GADGETUP";
}

TEST_F(UpdateStrGadTest, CloseWindow) {
    // Click close gadget (top-left of window, matching SimpleGad's pattern)
    int close_x = window_info.x + 10;
    int close_y = window_info.y + 5;
    
    Click(close_x, close_y);
    
    // Give VBlanks for the close event to propagate through Intuition
    RunCyclesWithVBlank(10, 50000);
    
    // Program should exit now
    EXPECT_TRUE(lxa_wait_exit(5000)) << "Program should exit after closing window";
    
    // Verify CLOSEWINDOW event in output
    std::string output = GetOutput();
    EXPECT_NE(output.find("close\n"), std::string::npos)
        << "Expected CLOSEWINDOW event. Output was: " << output;
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
