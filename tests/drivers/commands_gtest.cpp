/**
 * commands_gtest.cpp - Google Test suite for DOS Commands
 *
 * This suite ports legacy command tests to the new Google Test infrastructure.
 * Each test runs an m68k test program that exercises a specific DOS command.
 */

#include "lxa_test.h"

using namespace lxa::testing;

class CommandTest : public LxaTest {
protected:
    void SetUp() override {
        LxaTest::SetUp();
    }

    void RunCommandTest(const char* name, int timeout_ms = 5000, const char* passed = "Failed: 0") {
        RunTestProgram("SYS:Tests/Commands/" + std::string(name), timeout_ms, "", passed);
    }
};

TEST_F(CommandTest, Assign) {
    RunCommandTest("Assign");
}

TEST_F(CommandTest, Avail) {
    RunCommandTest("Avail", 5000, "All AVAIL tests passed.");
}

TEST_F(CommandTest, Break) {
    RunCommandTest("Break");
}

TEST_F(CommandTest, Copy) {
    RunCommandTest("Copy");
}

TEST_F(CommandTest, Delete) {
    RunCommandTest("Delete");
}

TEST_F(CommandTest, Dir) {
    RunCommandTest("Dir");
}

TEST_F(CommandTest, Eval) {
    RunCommandTest("Eval");
}

TEST_F(CommandTest, FileNote) {
    RunCommandTest("FileNote");
}

TEST_F(CommandTest, Join) {
    RunCommandTest("Join");
}

TEST_F(CommandTest, List) {
    RunCommandTest("List");
}

TEST_F(CommandTest, MakeDir) {
    RunCommandTest("MakeDir");
}

TEST_F(CommandTest, Protect) {
    RunCommandTest("Protect");
}

TEST_F(CommandTest, Rename) {
    RunCommandTest("Rename");
}

TEST_F(CommandTest, Run) {
    RunCommandTest("run_test");
}

TEST_F(CommandTest, Search) {
    RunCommandTest("Search");
}

TEST_F(CommandTest, SetEnv) {
    RunCommandTest("SetEnv");
}

TEST_F(CommandTest, Sort) {
    RunCommandTest("Sort");
}

TEST_F(CommandTest, Status) {
    RunCommandTest("Status");
}

TEST_F(CommandTest, SysCmd) {
    RunCommandTest("SysCmd");
}

TEST_F(CommandTest, Type) {
    RunCommandTest("Type");
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
