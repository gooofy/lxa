/**
 * misc_gtest.cpp - Google Test suite for miscellaneous libraries and stress tests
 *
 * Covers Icon, Workbench, IffParse, ASL and Stress tests.
 */

#include "lxa_test.h"
#include <fstream>

using namespace lxa::testing;

class MiscTest : public LxaWindowTest {
protected:
    void SetUp() override {
        LxaTest::SetUp();
    }

    void RunMiscTest(const char* category, const char* name, int timeout_ms = 5000, const char* passed = "PASS") {
        RunTestProgram("SYS:Tests/" + std::string(category) + "/" + std::string(name), timeout_ms, "", passed);
    }
};

TEST_F(MiscTest, IconToolType) {
    RunMiscTest("Icon", "ToolType");
}

TEST_F(MiscTest, IconDiskObject) {
    RunMiscTest("Icon", "DiskObject");
}

TEST_F(MiscTest, IconV44) {
    RunMiscTest("Icon", "IconV44");
}

TEST_F(MiscTest, WorkbenchAppObjects) {
    RunMiscTest("Workbench", "AppObjects");
}

TEST_F(MiscTest, WorkbenchAppObjectsV44) {
    RunMiscTest("Workbench", "AppObjectsV44", 5000, "PASS: workbench/appobjectsv44 all tests passed");
}

TEST_F(MiscTest, IffParseBasic) {
    // We need to provide the test.iff file in T:
    std::string src_path = std::string(FindSamplesPath()) + "/Tests/IffParse/test.iff";
    std::string dst_path = t_dir_path + "/test.iff";
    
    // Copy the file manually to the T: directory created by LxaTest
    std::ifstream src(src_path, std::ios::binary);
    std::ofstream dst(dst_path, std::ios::binary);
    dst << src.rdbuf();
    
    RunMiscTest("IffParse", "Basic");
}

TEST_F(MiscTest, AslFileRequest) {
    RunMiscTest("asl", "filerequest", 5000, "PASS\n");
}

TEST_F(MiscTest, AslScreenModeRequest) {
    RunMiscTest("asl", "screenmoderequest", 5000, "PASS\n");
}

TEST_F(MiscTest, UtilityTagItems) {
    RunMiscTest("Utility", "TagItems");
}

TEST_F(MiscTest, ExpansionConfigDevChain) {
    RunMiscTest("Expansion", "ConfigDevChain");
}

TEST_F(MiscTest, ExpansionMemConfig) {
    RunMiscTest("Expansion", "MemConfig");
}

TEST_F(MiscTest, ExpansionBoardConfig) {
    RunMiscTest("Expansion", "BoardConfig");
}

TEST_F(MiscTest, ExpansionDosBinding) {
    RunMiscTest("Expansion", "DosBinding");
}

TEST_F(MiscTest, AslFontRequestVarargs) {
    RunProgram("SYS:FontReq", "", 5000);

    ASSERT_TRUE(WaitForWindows(1, 5000))
        << "Font requester did not open within 5 seconds";

    lxa_window_info_t window_info;
    ASSERT_TRUE(GetWindowInfo(0, &window_info))
        << "Could not get font requester window info";

    for (int i = 0; i < 100; i++) {
        RunCycles(10000);
    }
    RunCyclesWithVBlank(20, 50000);

    int cancel_x = window_info.x + window_info.width - 8 - 60 + 30;
    int cancel_y = window_info.y + window_info.height - 20 - 14 + 7;

    Click(cancel_x, cancel_y);
    RunCyclesWithVBlank(20, 50000);

    bool exited = lxa_wait_exit(5000);
    if (!exited) {
        Click(window_info.x + 10, window_info.y + 5);
        exited = lxa_wait_exit(3000);
    }

    EXPECT_TRUE(exited) << "FontReq should exit after Cancel button";

    std::string output = GetOutput();
    EXPECT_NE(output.find("requester allocated"), std::string::npos)
        << output;
    EXPECT_NE(output.find("no font"), std::string::npos)
        << output;
}

TEST_F(MiscTest, StressFilesystem) {
    RunMiscTest("Stress", "Filesystem", 30000, "PASS: All filesystem stress tests passed");
}

TEST_F(MiscTest, StressMemory) {
    RunMiscTest("Stress", "Memory", 30000, "PASS: All memory stress tests passed");
}

// Phase 141 (v0.9.x): Race fixed — SetSignal(0,mask) moved before CreateNewProc
// so the pre-clear cannot discard a signal already sent by the child.
TEST_F(MiscTest, StressTasks) {
    RunMiscTest("Stress", "Tasks", 60000, "PASS: All task stress tests passed");
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
