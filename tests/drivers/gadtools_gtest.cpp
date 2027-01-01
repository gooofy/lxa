#include "lxa_test.h"

using namespace lxa::testing;

class GadToolsTest : public LxaTest {
protected:
    void RunGadToolsTest(const char *name, int timeout_ms = 5000, const char* passed = "PASS") {
        RunTestProgram("SYS:Tests/GadTools/" + std::string(name), timeout_ms, "", passed);
    }
};

TEST_F(GadToolsTest, GadgetAttrs) {
    RunGadToolsTest("GadgetAttrs");
}

TEST_F(GadToolsTest, ContextRefresh) {
    RunGadToolsTest("ContextRefresh");
}

TEST_F(GadToolsTest, DrawBevelBox) {
    RunGadToolsTest("DrawBevelBox", 5000, "PASS\n");
}

TEST_F(GadToolsTest, MenuAPI) {
    RunGadToolsTest("MenuAPI");
}

TEST_F(GadToolsTest, MessageFilters) {
    RunGadToolsTest("MessageFilters");
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
