/**
 * simpleimage_gtest.cpp - Google Test driver for the SimpleImage sample
 *
 * DrawImage() in a window without title and gadgets: a picture in one color, and the same
 * one in another with a ground (PlanePick, PlaneOnOff). Both keep their shape and nothing
 * else is drawn.
 */

#include "lxa_test.h"

using namespace lxa::testing;

namespace {

/* the picture in samples/intuition/simpleimage.c */
const std::vector<std::string> KEY = {
    "..####..............",
    ".##..##.............",
    "##....##############",
    "##....##############",
    ".##..##.........##.#",
    "..####..........##.#",
    "................##..",
};

struct DrawnKey { int x, y, pen, ground; };
constexpr DrawnKey FIRST = {22, 14, 1, 0}, SECOND = {118, 57, 3, 2};

}  // namespace

/* ============================================================================
 * Behavioral tests (rootless mode, event-driven)
 * ============================================================================ */

class SimpleImageTest : public LxaUITest {
protected:
    void SetUp() override {
        LxaUITest::SetUp();

        ASSERT_EQ(lxa_load_program("SYS:SimpleImage", ""), 0);
        ASSERT_TRUE(WaitForWindows(1, 5000));
        ASSERT_TRUE(GetWindowInfo(0, &window_info));

        /* Let program initialize and draw images */
        RunCyclesWithVBlank(30);
    }
};

TEST_F(SimpleImageTest, WindowSize) {
    EXPECT_EQ(window_info.width, 172);
    EXPECT_EQ(window_info.height, 84);
}

TEST_F(SimpleImageTest, WindowHasNoBorderTop) {
    /* Without a title and system gadgets the frame is as thin at the top as below */
    EXPECT_NE(GetOutput().find("frame 4, 2, 4, 2\n"), std::string::npos) << GetOutput();
}

TEST_F(SimpleImageTest, TwoImagesDrawn) {
    EXPECT_TRUE(lxa_wait_exit(10000)) << "Program should complete within 10 seconds";

    std::string output = GetOutput();
    size_t first = output.find("key at 22,14\n"), second = output.find("key at 118,57\n");

    EXPECT_NE(first, std::string::npos) << output;
    EXPECT_NE(second, std::string::npos) << output;
    EXPECT_LT(first, second) << output;
}

TEST_F(SimpleImageTest, ProgramExitsCleanly) {
    EXPECT_TRUE(lxa_is_running()) << "the window stays for two seconds";
    EXPECT_TRUE(lxa_wait_exit(10000)) << "Program should complete within 10 seconds";
    EXPECT_EQ(lxa_get_exit_code(), 0);
    EXPECT_NE(GetOutput().find("closed\n"), std::string::npos) << GetOutput();
    EXPECT_EQ(lxa_get_window_count(), 0);
}

/* ============================================================================
 * Pixel verification tests (non-rootless mode)
 * ============================================================================ */

class SimpleImagePixelTest : public LxaUITest {
protected:
    void SetUp() override {
        /* Disable rootless so Intuition renders to screen bitmap */
        config.rootless = false;

        LxaUITest::SetUp();

        ASSERT_EQ(lxa_load_program("SYS:SimpleImage", ""), 0);
        ASSERT_TRUE(WaitForWindows(1, 5000));
        ASSERT_TRUE(GetWindowInfo(0, &window_info));

        /* Let rendering complete */
        WaitForEventLoop(100, 10000);
        RunCyclesWithVBlank(50, 100000);
        lxa_flush_display();
    }

    /* does a key cover this place in the window? */
    static bool InKey(const DrawnKey& key, int x, int y) {
        return x >= key.x && x < key.x + (int)KEY[0].size() && y >= key.y && y < key.y + (int)KEY.size();
    }

    void CheckKey(const DrawnKey& key) {
        for (int y = 0; y < (int)KEY.size(); y++)
            for (int x = 0; x < (int)KEY[y].size(); x++)
                EXPECT_EQ(ReadPixel(window_info.x + key.x + x, window_info.y + key.y + y),
                          KEY[y][x] == '#' ? key.pen : key.ground) << "column " << x << ", row " << y;
    }
};

TEST_F(SimpleImagePixelTest, FirstImageVisible) {
    CheckKey(FIRST);
}

TEST_F(SimpleImagePixelTest, SecondImageVisible) {
    CheckKey(SECOND);
}

TEST_F(SimpleImagePixelTest, NoThirdImage) {
    /* everything inside of the frame (4, 2, 4, 2) that no key covers is ground */
    int drawn = 0;

    for (int y = 2; y < window_info.height - 2; y++)
        for (int x = 4; x < window_info.width - 4; x++)
            if (!InKey(FIRST, x, y) && !InKey(SECOND, x, y))
                drawn += ReadPixel(window_info.x + x, window_info.y + y) != 0;
    EXPECT_EQ(drawn, 0) << "pixels beside the two keys";
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
