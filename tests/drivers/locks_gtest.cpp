/* Several layer locks at once (src/rom/lxa_locks.c): nobody starves and nobody waits
 * for good. */
#include "lxa_test.h"

using namespace lxa::testing;

class LocksTest : public LxaUITest, public ::testing::WithParamInterface<int> {
protected:
    void Run(const char *program, const std::string &args, const char *last) {
        int result = RunProgram((std::string("SYS:Tests/Intuition/") + program).c_str(), args.c_str(), 120000);
        std::string output = GetOutput();

        EXPECT_EQ(result, 0) << output;
        EXPECT_NE(output.find(last), std::string::npos) << output;
        EXPECT_EQ(output.find("FAIL:"), std::string::npos) << output;
    }
};

/* Two tasks draw without a pause.  The limits, in ticks: OpenWindow(), MoveWindow(),
 * CloseWindow() (at most twice the longest on AmigaOS 3.1, there up to 17, 17 and 13
 * with the same priority, 3, 11 and 6 with a higher one), the menu button (3), a drag
 * (5), and how long one of the drawing tasks has to wait (19). */
TEST_F(LocksTest, StarveTextSamePriority) { Run("Starve", "text 0 34 34 26 10 10 24", "PASS: end"); }
TEST_F(LocksTest, StarveFillSamePriority) { Run("Starve", "fill 0 34 34 26 10 10 24", "PASS: end"); }
TEST_F(LocksTest, StarveBothSamePriority) { Run("Starve", "both 0 34 34 26 10 10 24", "PASS: end"); }
TEST_F(LocksTest, StarveTextHigherPriority) { Run("Starve", "text 1 6 22 6 10 10 24", "PASS: end"); }
TEST_F(LocksTest, StarveFillHigherPriority) { Run("Starve", "fill 1 6 22 6 10 10 24", "PASS: end"); }
TEST_F(LocksTest, StarveBothHigherPriority) { Run("Starve", "both 1 6 22 6 10 10 24", "PASS: end"); }

/* tasks take layers in every way, also with one locked already; the seed */
TEST_P(LocksTest, Stress) {
    Run("LockStress", std::to_string(GetParam()) + " 30", "PASS: the end");
}

INSTANTIATE_TEST_SUITE_P(Seeds, LocksTest, ::testing::Range(1, 5));

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
