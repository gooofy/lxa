/**
 * exec_gtest.cpp - Google Test suite for Exec library functions
 *
 * This suite ports legacy exec tests to the new Google Test infrastructure.
 * Each test runs an m68k test program and verifies its output.
 */

#include <gtest/gtest-spi.h>

#include "lxa_test.h"
#include <regex>

using namespace lxa::testing;

class ExecTest : public LxaTest {
protected:
    void SetUp() override {
        LxaTest::SetUp();
    }

    void RunExecTest(const char* name, int timeout_ms = 5000, const char* passed = "PASS") {
        RunTestProgram("SYS:Tests/Exec/" + std::string(name), timeout_ms, "", passed);
    }
};

TEST_F(ExecTest, Lists) {
    RunExecTest("Lists");
}

TEST_F(ExecTest, Memory) {
    RunExecTest("Memory");
}

TEST_F(ExecTest, BattClock) {
    RunExecTest("BattClock", 10000);
}

TEST_F(ExecTest, MsgPort) {
    RunExecTest("MsgPort");
}

TEST_F(ExecTest, Multitask) {
    // Multitask test waits for 0.5s and does some work, give it more time
    RunExecTest("Multitask", 10000);
}

TEST_F(ExecTest, RawDoFmt) {
    RunExecTest("RawDoFmt");
}

TEST_F(ExecTest, Resources) {
    RunExecTest("Resources");
}

TEST_F(ExecTest, SignalPingPong) {
    RunExecTest("SignalPingPong");
}

TEST_F(ExecTest, Signals) {
    RunExecTest("Signals");
}

TEST_F(ExecTest, Sync) {
    RunExecTest("Sync");
}

TEST_F(ExecTest, NullSafety) {
    RunExecTest("NullSafety");
}

TEST_F(ExecTest, Tasks) {
    RunExecTest("Tasks");
}

TEST_F(ExecTest, Library) {
    RunExecTest("Library");
}

TEST_F(ExecTest, LibLoad) {
    RunExecTest("LibLoad", 30000, "PASS: the end");
}

TEST_F(ExecTest, AllMemory) {
    RunExecTest("AllMemory", 180000, "PASS: the end");
}

TEST_F(ExecTest, LibraryLxa) {
    RunExecTest("LibraryLxa", 5000, "PASS: All tests passed");
}

TEST_F(ExecTest, MathIeeeSingBas) {
    RunExecTest("MathIeeeSingBas");
}

TEST_F(ExecTest, MathIeeeSingBasMulDiv) {
    RunExecTest("MathIeeeSingBasMulDiv");
}

TEST_F(ExecTest, MathIeeeDoubTrans) {
    RunExecTest("MathIeeeDoubTrans");
}

TEST_F(ExecTest, MathFFP) {
    RunExecTest("MathFFP");
}

TEST_F(ExecTest, Locale) {
    RunExecTest("Locale");
}

TEST_F(ExecTest, Keymap) {
    RunExecTest("Keymap");
}

TEST_F(ExecTest, StructOffsets) {
    RunExecTest("StructOffsets");
}

TEST_F(ExecTest, ExecVerify) {
    RunExecTest("ExecVerify");
}

TEST_F(ExecTest, Interrupts) {
    RunExecTest("Interrupts");
}

TEST_F(ExecTest, ExecMisc) {
    RunExecTest("ExecMisc");
}

/* What ExpectPassed() says of a program that ends in the way `how`; nothing if it passes. */
class CrashTest : public ExecTest {
protected:
    std::string Verdict(const char* how, const char* passed = "PASS: the end") {
        ::testing::TestPartResultArray results;
        std::string verdict;
        {
            ::testing::ScopedFakeTestPartResultReporter reporter(&results);
            RunTestProgram("SYS:Tests/Exec/Crash", 5000, how, passed);
        }
        for (int i = 0; i < results.size(); i++)
            verdict += results.GetTestPartResult(i).message();
        return verdict;
    }
};

TEST_F(CrashTest, None) {
    EXPECT_EQ(Verdict("none"), "");
}

// the text is there after the first step, so a program that stops then would pass
TEST_F(CrashTest, TextThatIsNotTheLast) {
    EXPECT_NE(Verdict("none", "PASS").find("only there"), std::string::npos);
}

TEST_F(CrashTest, InAnInterrupt) {
    EXPECT_NE(Verdict("interrupt").find("CPU exceptions"), std::string::npos);
}

TEST_F(CrashTest, OfAnotherProcess) {
    EXPECT_NE(Verdict("process").find("CPU exceptions"), std::string::npos);
}

TEST_F(CrashTest, TaskIsGone) {
    EXPECT_NE(Verdict("gone").find("only there"), std::string::npos);
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
