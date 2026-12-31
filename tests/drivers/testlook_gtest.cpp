/* Which look the drivers' lxa has (LXA_TEST_LOOK, lxa_test.h).  What the program
 * prints of it tests/cli/test_look.py compares, which starts this driver with
 * several looks. */
#include "lxa_test.h"

using namespace lxa::testing;

class TestLook : public LxaUITest {};

TEST_F(TestLook, WhatAProgramSees) {
    int result = RunProgram("SYS:Tests/Cli/clitool", "look", 60000);
    std::string output = GetOutput();

    EXPECT_EQ(result, 0) << output;
    EXPECT_NE(output.find("\nA "), std::string::npos) << output;
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
