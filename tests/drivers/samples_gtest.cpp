/**
 * samples_gtest.cpp - programs in samples/ that run without input and end by themselves
 *
 * They check their own results, which are those of AmigaOS 3.1, and return 10
 * when one is wrong; their output says which.
 */

#include "lxa_test.h"

using namespace lxa::testing;

class SampleTest : public LxaTest {
protected:
    void SetUp() override {
        LxaTest::SetUp();
    }

    void RunSample(const char* name, int timeout_ms = 5000) {
        std::string path = "SYS:" + std::string(name);
        int result = RunProgram(path.c_str(), "", timeout_ms);

        EXPECT_EQ(result, 0) << "Sample " << name << " says:\n" << GetOutput();
        EXPECT_EQ(ReportedErrors(GetOutput()), "") << "Sample " << name << " reports errors";
        EXPECT_EQ(lxa_get_exception_log(nullptr, 0), 0) << "Sample " << name << ": CPU exceptions";
    }
};

TEST_F(SampleTest, A2D) { RunSample("A2D"); }
TEST_F(SampleTest, AllocEntry) { RunSample("AllocEntry"); }
TEST_F(SampleTest, AskKeymap) { RunSample("AskKeymap"); }
// returns 10 when a font of the list does not open, or topaz 8 or 9 is missing
TEST_F(SampleTest, AvailFonts) { RunSample("AvailFonts"); }
TEST_F(SampleTest, BuildList) { RunSample("BuildList"); }
TEST_F(SampleTest, DeviceUse) { RunSample("DeviceUse"); }
TEST_F(SampleTest, FFPExample) { RunSample("FFPExample"); }
TEST_F(SampleTest, FFPTrans) { RunSample("FFPTrans"); }
TEST_F(SampleTest, FindBoards) { RunSample("FindBoards"); }
TEST_F(SampleTest, Hooks1) { RunSample("Hooks1"); }
TEST_F(SampleTest, IEEEDPExample) { RunSample("IEEEDPExample"); }
TEST_F(SampleTest, IStr) { RunSample("IStr"); }
// returns 10 when TextLength(), TextExtent(), TextFit() and the font do not agree
TEST_F(SampleTest, MeasureText) { RunSample("MeasureText"); }
TEST_F(SampleTest, Semaphore) { RunSample("Semaphore"); }
TEST_F(SampleTest, Signals) { RunSample("Signals"); }
TEST_F(SampleTest, SimpleTask) { RunSample("SimpleTask"); }
TEST_F(SampleTest, SoftInt) { RunSample("SoftInt"); }
TEST_F(SampleTest, Tag1) { RunSample("Tag1"); }
TEST_F(SampleTest, TaskList) { RunSample("TaskList"); }
TEST_F(SampleTest, Uptime) { RunSample("Uptime"); }
TEST_F(SampleTest, WBClone) { RunSample("WBClone"); }

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
