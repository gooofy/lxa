/**
 * rgbboxes_gtest.cpp - a program with a View of its own
 *
 * RGBBoxes (samples/graphics):
 * 1. makes a View and a ViewPort with GetColorMap() and LoadRGB4()
 * 2. draws three boxes and reads points of them back
 * 3. shows the View for a second
 * 4. brings the old one back, frees everything and ends with 0 if all was right
 */

#include "lxa_test.h"
using namespace lxa::testing;

class RGBBoxesTest : public LxaTest {
protected:
    void SetUp() override {
        LxaTest::SetUp();
    }
};

TEST_F(RGBBoxesTest, RunsToCompletion) {
    int result = RunProgram("SYS:RGBBoxes");

    EXPECT_EQ(result, 0) << "RGBBoxes should exit cleanly";

    std::string output = GetOutput();

    EXPECT_NE(output.find("colors set: 8\n"), std::string::npos) << output;
    EXPECT_NE(output.find("light: 0\nlight: 1\nlight: 2\nlight: 4\nlight: 3\nlight: 5\nlight: 6\nlight: 7\n"),
              std::string::npos)
        << "each box alone, each two and all three together: " << output;
    EXPECT_NE(output.find("the view is in use: yes\n"), std::string::npos) << output;
    EXPECT_NE(output.find("the old one is back: yes\nfinished\n"), std::string::npos) << output;
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
