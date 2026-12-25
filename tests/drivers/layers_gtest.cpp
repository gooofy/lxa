/**
 * layers_gtest.cpp - Google Test suite for layers.library
 */

#include "lxa_test.h"

using namespace lxa::testing;

class LayerTest : public LxaTest {
protected:
    void SetUp() override {
        LxaTest::SetUp();
    }

    void RunLayerTest(const char* name, int timeout_ms = 5000) {
        std::string path = "SYS:Tests/Layers/" + std::string(name);
        int result = RunProgram(path.c_str(), "", timeout_ms);
        
        std::string output = GetOutput();
        
        if (result != 0 || output.find("FAIL:") != std::string::npos) {
            SCOPED_TRACE("Test Output:\n" + output);
        }

        EXPECT_EQ(result, 0) << "Test " << name << " exited with non-zero code";
        
        bool passed = (output.find("PASS") != std::string::npos) || 
                      (output.find("SUCCESS") != std::string::npos) ||
                      (output.find("All tests passed!") != std::string::npos) ||
                      (output.find("Done.") != std::string::npos);
        
        EXPECT_TRUE(passed) << "Test " << name << " did not report success";
    }
};

TEST_F(LayerTest, ClipRects) { RunLayerTest("ClipRects"); }
TEST_F(LayerTest, CoreOps) { RunLayerTest("CoreOps"); }
TEST_F(LayerTest, LayerInfo) { RunLayerTest("LayerInfo"); }
TEST_F(LayerTest, Locking) { RunLayerTest("Locking"); }
TEST_F(LayerTest, ScrollLayer) { RunLayerTest("ScrollLayer"); }
TEST_F(LayerTest, TagLayers) { RunLayerTest("TagLayers"); }
TEST_F(LayerTest, Visibility) { RunLayerTest("Visibility"); }
TEST_F(LayerTest, UpdateRearrange) { RunLayerTest("UpdateRearrange"); }
TEST_F(LayerTest, VisibilityV45) { RunLayerTest("VisibilityV45"); }
TEST_F(LayerTest, SmartRefresh) { RunLayerTest("SmartRefresh", 10000); }

/* One task's window operation repairs the windows below; another closes such a
 * window meanwhile and fills the free memory with 0x55555555.  Nobody may
 * follow that as a pointer (3.1 finishes: probe intuition/closerace). */
TEST_F(LayerTest, RepairWhileWindowsClose) {
    ::testing::internal::CaptureStdout();
    int result = RunProgram("SYS:Tests/Probes/intuition/closerace", "", 20000);
    std::string log = ::testing::internal::GetCapturedStdout();
    size_t bad = log.find("invalid address 0x5555");

    EXPECT_EQ(result, 0);
    EXPECT_NE(GetOutput().find("done opened=1"), std::string::npos);
    EXPECT_EQ(bad, std::string::npos) << log.substr(bad == std::string::npos ? 0 : bad, 300);
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
