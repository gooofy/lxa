/**
 * dos_gtest.cpp - Google Test suite for DOS library functions
 *
 * This suite ports legacy dos tests to the new Google Test infrastructure.
 * Each test runs an m68k test program and verifies its output.
 */

#include "lxa_test.h"

using namespace lxa::testing;

class DosTest : public LxaTest {
protected:
    void SetUp() override {
        LxaTest::SetUp();
    }

    void RunDosTest(const char* name, int timeout_ms = 5000, const char* passed = "Failed: 0") {
        // The programs create and delete files in their current directory
        // (their own).  The ref_expected_outputs shards run the same
        // programs in parallel, so run a private copy in this test's RAM:.
        std::string path = "SYS:Tests/Dos/" + std::string(name);
        const char *samples = FindSamplesPath();
        if (samples && !ram_dir_path.empty()) {
            // only the program: the shards create and delete files there
            std::string cmd = "mkdir -p '" + ram_dir_path + "/Tests/Dos' && cp '" + std::string(samples) +
                              "/Tests/Dos/" + name + "' '" + ram_dir_path + "/Tests/Dos/'";
            ASSERT_EQ(system(cmd.c_str()), 0) << cmd;
            path = "RAM:Tests/Dos/" + std::string(name);
        }
        RunTestProgram(path, timeout_ms, "", passed);
    }
};

TEST_F(DosTest, LateRace) {
    RunDosTest("LateRace", 20000, "PASS");
}

TEST_F(DosTest, SharedHandle) {
    RunDosTest("SharedHandle", 60000, "PASS");
}

TEST_F(DosTest, DiscardCost) {
    RunDosTest("DiscardCost", 20000, "PASS");
}

TEST_F(DosTest, CharIO) {
    RunDosTest("CharIO", 5000, "All character I/O tests completed.");
}

TEST_F(DosTest, CreateDir) {
    RunDosTest("CreateDir");
}

TEST_F(DosTest, FHUtils) {
    RunDosTest("FHUtils", 5000, "=== All Tests Completed ===");
}

TEST_F(DosTest, FileIO) {
    RunDosTest("FileIO", 5000, "All tests passed!");
}

TEST_F(DosTest, HelloWorld) {
    RunDosTest("HelloWorld", 5000, "Hello, World!");
}

TEST_F(DosTest, LockShared) {
    RunDosTest("LockShared", 5000, "All tests passed!");
}

TEST_F(DosTest, MatchFirst) {
    RunDosTest("MatchFirst", 5000, "=== All Tests Completed ===");
}

TEST_F(DosTest, PathNavigation) {
    RunDosTest("PathNavigation", 5000, "PASS\n");
}

TEST_F(DosTest, PathUtils) {
    RunDosTest("PathUtils", 5000, "Done.");
}

TEST_F(DosTest, Patterns) {
    RunDosTest("Patterns", 5000, "Total: ");
}

TEST_F(DosTest, ReadArgsEmpty) {
    RunDosTest("ReadArgsEmpty");
}

TEST_F(DosTest, ReadArgsFull) {
    // ReadArgsFull might take a bit longer as it tests many combinations
    RunDosTest("ReadArgsFull", 10000);
}

TEST_F(DosTest, ProcessAdvanced) {
    // ProcessAdvanced runs multiple commands, give it more time
    RunDosTest("ProcessAdvanced", 90000);
}

TEST_F(DosTest, VPrintf) {
    RunDosTest("VPrintf", 5000, "All VPrintf tests completed.");
}

TEST_F(DosTest, DeleteRename) {
    RunDosTest("DeleteRename");
}

TEST_F(DosTest, DirEnum) {
    RunDosTest("DirEnum");
}

TEST_F(DosTest, ExamineEdge) {
    RunDosTest("ExamineEdge");
}

TEST_F(DosTest, FileIOAdvanced) {
    RunDosTest("FileIOAdvanced");
}

TEST_F(DosTest, SoftLink) {
    RunDosTest("SoftLink");
}

TEST_F(DosTest, FileIOErrors) {
    RunDosTest("FileIOErrors");
}

TEST_F(DosTest, LockExamine) {
    RunDosTest("LockExamine", 5000, "All tests passed!");
}

TEST_F(DosTest, LockRecord) {
    RunDosTest("LockRecord");
}

TEST_F(DosTest, LockRecords) {
    RunDosTest("LockRecords");
}

TEST_F(DosTest, UnLockRecord) {
    RunDosTest("UnLockRecord");
}

TEST_F(DosTest, UnLockRecords) {
    RunDosTest("UnLockRecords");
}

TEST_F(DosTest, SplitName) {
    RunDosTest("SplitName");
}

TEST_F(DosTest, ChangeMode) {
    RunDosTest("ChangeMode");
}

TEST_F(DosTest, SameDevice) {
    RunDosTest("SameDevice");
}

TEST_F(DosTest, ErrorReportLong) {
    RunDosTest("ErrorReportLong", 5000, "PASS: the end");
}

TEST_F(DosTest, ErrorReport) {
    RunDosTest("ErrorReport", 15000);
}

TEST_F(DosTest, GetConsoleTask) {
    RunDosTest("GetConsoleTask");
}

TEST_F(DosTest, SetConsoleTask) {
    RunDosTest("SetConsoleTask");
}

TEST_F(DosTest, GetFileSysTask) {
    RunDosTest("GetFileSysTask");
}

TEST_F(DosTest, GetArgStr) {
    RunDosTest("GetArgStr");
}

TEST_F(DosTest, CliInitNewcli) {
    RunDosTest("CliInitNewcli");
}

TEST_F(DosTest, CliInitRun) {
    RunDosTest("CliInitRun");
}

TEST_F(DosTest, SetArgStr) {
    RunDosTest("SetArgStr");
}

TEST_F(DosTest, SetFileSysTask) {
    RunDosTest("SetFileSysTask");
}

TEST_F(DosTest, RemDosEntry) {
    RunDosTest("RemDosEntry");
}

TEST_F(DosTest, AddDosEntry) {
    RunDosTest("AddDosEntry");
}

TEST_F(DosTest, MakeDosEntry) {
    RunDosTest("MakeDosEntry");
}

TEST_F(DosTest, FreeDosEntry) {
    RunDosTest("FreeDosEntry");
}

TEST_F(DosTest, AddSegment) {
    RunDosTest("AddSegment");
}

TEST_F(DosTest, ReadItem) {
    RunDosTest("ReadItem");
}

TEST_F(DosTest, Format) {
    RunDosTest("Format");
}

TEST_F(DosTest, Relabel) {
    RunDosTest("Relabel");
}

TEST_F(DosTest, Inhibit) {
    RunDosTest("Inhibit");
}

TEST_F(DosTest, AddBuffers) {
    RunDosTest("AddBuffers");
}

TEST_F(DosTest, SetOwner) {
    RunDosTest("SetOwner");
}

TEST_F(DosTest, LockLeak) {
    RunDosTest("LockLeak");
}

TEST_F(DosTest, RenameOpen) {
    RunDosTest("RenameOpen");
}

TEST_F(DosTest, SeekConsole) {
    RunDosTest("SeekConsole");
}

TEST_F(DosTest, SpecialChars) {
    RunDosTest("SpecialChars");
}

TEST_F(DosTest, UnLoadSeg) {
    RunDosTest("UnLoadSeg");
}

TEST_F(DosTest, DosObject) {
    RunDosTest("DosObject");
}

TEST_F(DosTest, CasePath) {
    RunDosTest("CasePath");
}

TEST_F(DosTest, AssignNotify) {
    RunDosTest("AssignNotify", 10000);
}

TEST_F(DosTest, BufferedIO) {
    RunDosTest("BufferedIO", 10000);
}

TEST_F(DosTest, CopyVarsMemory) {
    RunDosTest("CopyVarsMemory", 60000, "PASS\n");
}

TEST_F(DosTest, ConDiskInfo) {
    RunDosTest("ConDiskInfo", 20000, "PASS");
}

TEST_F(DosTest, LoadSegRuntime) {
    RunDosTest("LoadSegRuntime", 10000);
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
