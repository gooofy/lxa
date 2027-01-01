/**
 * intuitext_gtest.cpp - Google Test driver for the IntuiText sample
 *
 * - A window without a size is as large as the screen; without a title and system gadgets
 *   its frame is as thin at the top as below.
 * - PrintIText() draws each text of a list and a single one, each at its place and in its
 *   colors.
 */

#include "lxa_test.h"

using namespace lxa::testing;

namespace {

struct Written { std::string text; int x, y; };

/* what samples/intuition/intuitext.c writes, with the upper left corner in the window */
struct Expected { const char *text; int x, y, pen, ground; };
const Expected TEXTS[] = {
    {"23:25", 36, 20, 1, 0},
    {"Night train to Bergen", 52, 32, 3, 0},
    {"Platform 9", 236, 20, 2, 3},
    {"40 minutes late", 640 - 4 - 8 - 15 * 8, 60, 1, 0},
};
constexpr int FONT_WIDTH = 8, FONT_HEIGHT = 8, BASELINE = 6;

}  // namespace

class IntuiTextBase : public LxaUITest {
protected:
    std::vector<Written> written;

    void Load() {
        lxa_set_text_hook([](const char *s, int n, int x, int y, void *ud) {
            ((std::vector<Written>*)ud)->push_back({std::string(s, n), x, y});
        }, &written);
        ASSERT_EQ(lxa_load_program("SYS:IntuiText", ""), 0);
        ASSERT_TRUE(WaitForWindows(1, 5000));
        ASSERT_TRUE(GetWindowInfo(0, &window_info));
    }

    void TearDown() override {
        lxa_clear_text_hook();
        LxaUITest::TearDown();
    }
};

/* ============================================================================
 * Behavioral tests (rootless mode, event-driven)
 * ============================================================================ */

class IntuiTextTest : public IntuiTextBase {
protected:
    void SetUp() override {
        LxaUITest::SetUp();
        ASSERT_NO_FATAL_FAILURE(Load());

        /* Let program initialize and draw text */
        RunCyclesWithVBlank(30);
    }
};

TEST_F(IntuiTextTest, WindowOpensFullScreen) {
    lxa_screen_info_t screen_info;
    ASSERT_TRUE(lxa_get_screen_info(&screen_info));

    EXPECT_EQ(window_info.width, screen_info.width);
    EXPECT_EQ(window_info.height, screen_info.height);
}

TEST_F(IntuiTextTest, WindowHasNoBorderTop) {
    EXPECT_NE(GetOutput().find("window 640x256, frame 4, 2, 4, 2\n"), std::string::npos) << GetOutput();
}

TEST_F(IntuiTextTest, TextDrawnAndExitsCleanly) {
    EXPECT_TRUE(lxa_is_running()) << "the window stays for two seconds";
    EXPECT_TRUE(lxa_wait_exit(10000)) << "Program should complete within 10 seconds";
    EXPECT_EQ(lxa_get_exit_code(), 0);

    for (const Expected& e : TEXTS)
        EXPECT_EQ(std::count_if(written.begin(), written.end(), [&](const Written& w) {
            return w.text == e.text && w.x == e.x && w.y == e.y + BASELINE;
        }), 1) << e.text;

    std::string output = GetOutput();
    EXPECT_NE(output.find("three texts written\none text written at the right\nclosed\n"), std::string::npos) << output;
}

/* ============================================================================
 * Pixel verification tests (non-rootless mode)
 * ============================================================================ */

class IntuiTextPixelTest : public IntuiTextBase {
protected:
    void SetUp() override {
        /* Disable rootless so Intuition renders window frames to screen bitmap */
        config.rootless = false;

        LxaUITest::SetUp();
        ASSERT_NO_FATAL_FAILURE(Load());

        /* Let rendering complete */
        WaitForEventLoop(100, 10000);
        RunCyclesWithVBlank(50, 100000);
    }
};

TEST_F(IntuiTextPixelTest, TextIsVisible) {
    lxa_flush_display();
    for (const Expected& e : TEXTS) {
        int letters = 0, ground = 0, other = 0, width = (int)strlen(e.text) * FONT_WIDTH;

        for (int y = 0; y < FONT_HEIGHT; y++)
            for (int x = 0; x < width; x++) {
                int pen = ReadPixel(window_info.x + e.x + x, window_info.y + e.y + y);
                letters += pen == e.pen;
                ground += pen == e.ground;
                other += pen != e.pen && pen != e.ground;
            }
        EXPECT_GT(letters, 10) << e.text;
        EXPECT_GT(ground, 10) << e.text;
        EXPECT_EQ(other, 0) << e.text;
    }
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
