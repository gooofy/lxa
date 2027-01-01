/**
 * rawkey_gtest.cpp - raw keyboard input via IDCMP
 *
 * InputEvents (samples/intuition) prints the keys and mouse events of its window.
 * Verifies key down/up events, key-to-ASCII conversion, shift qualifier,
 * and space key code.
 */

#include "lxa_test.h"

using namespace lxa::testing;

/* Amiga raw key codes */
constexpr int RAWKEY_A = 0x20;
constexpr int RAWKEY_SPACE = 0x40;
constexpr int IEQUALIFIER_LSHIFT = 0x0001;

class RawKeyTest : public LxaUITest {
protected:
    void SetUp() override {
        LxaUITest::SetUp();
        
        ASSERT_EQ(lxa_load_program("SYS:InputEvents", ""), 0);
        ASSERT_TRUE(WaitForWindows(1, 10000));
        ASSERT_TRUE(GetWindowInfo(0, &window_info));
        
        WaitForEventLoop(100, 10000);
        ClearOutput();
    }
};

TEST_F(RawKeyTest, WindowOpens) {
    EXPECT_GT(window_info.width, 0);
    EXPECT_GT(window_info.height, 0);
}

TEST_F(RawKeyTest, SimpleKeyPress) {
    PressKey(RAWKEY_A, 0);
    RunCyclesWithVBlank(20, 50000);
    for (int i = 0; i < 50; i++) RunCycles(10000);
    
    std::string output = GetOutput();
    /* down with the letter that RawKeyConvert() makes of it, then up */
    EXPECT_EQ(output, "key $20 down 'a' = 97\nkey $20 up\n");
}

TEST_F(RawKeyTest, ShiftedKeyPress) {
    ClearOutput();
    
    PressKey(RAWKEY_A, IEQUALIFIER_LSHIFT);
    RunCyclesWithVBlank(20, 50000);
    for (int i = 0; i < 50; i++) RunCycles(10000);
    
    std::string output = GetOutput();
    /* the qualifier is in the message, and it makes the letter a capital */
    EXPECT_NE(output.find("shift + key $20 down 'A' = 65\n"), std::string::npos) << output;
}

TEST_F(RawKeyTest, SpaceKey) {
    ClearOutput();
    
    PressKey(RAWKEY_SPACE, 0);
    RunCyclesWithVBlank(20, 50000);
    for (int i = 0; i < 50; i++) RunCycles(10000);
    
    std::string output = GetOutput();
    EXPECT_EQ(output, "key $40 down ' ' = 32\nkey $40 up\n");
}

TEST_F(RawKeyTest, CloseGadgetExit) {
    ClearOutput();
    
    lxa_click_close_gadget(0);
    
    ASSERT_TRUE(lxa_wait_exit(5000));
    EXPECT_NE(GetOutput().find("window closed by its gadget"), std::string::npos) << GetOutput();
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
