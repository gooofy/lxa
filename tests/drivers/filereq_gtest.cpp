/**
 * filereq_gtest.cpp - Google Test version of FileReq test
 *
 * Tests the FileReq sample which demonstrates ASL file requesters.
 */

#include "lxa_test.h"

using namespace lxa::testing;

// the gadget IDs of AmigaOS 3.1's requester
enum { GID_OK = 1, GID_CANCEL = 2, GID_DRAWER = 9, GID_LIST = 12 };

class FileReqTest : public LxaUITest {
protected:
    bool FindGadget(int id, lxa_gadget_info_t *info) {
        for (int i = 0; i < GetGadgetCount(); i++)
            if (GetGadgetInfo(i, info) && info->gadget_id == id)
                return true;
        return false;
    }

    bool ClickGadgetID(int id) {
        lxa_gadget_info_t g;

        if (!FindGadget(id, &g))
            return false;
        Click(window_info.x + g.left + g.width / 2, window_info.y + g.top + g.height / 2);
        RunFrames(5);
        return true;
    }

    void SetUp() override {
        LxaUITest::SetUp();
        
        // Load the FileReq program
        ASSERT_EQ(lxa_load_program("SYS:FileReq", ""), 0) 
            << "Failed to load FileReq";
        
        // Wait for file requester window to open
        ASSERT_TRUE(WaitForWindows(1, 5000)) 
            << "File requester did not open within 5 seconds";
        
        // Get window information
        ASSERT_TRUE(GetWindowInfo(0, &window_info)) 
            << "Could not get window info";
        
        // The drawer is read once the gadgets are there
        RunFrames(60);
    }
};

TEST_F(FileReqTest, RequesterOpens) {
    EXPECT_GE(window_info.width, 200) << "File requester should have reasonable width";
    EXPECT_GE(window_info.height, 100) << "File requester should have reasonable height";
}

TEST_F(FileReqTest, WindowPositionAndSize) {
    // FileReq sample sets LeftEdge=0, TopEdge=0, Width=320, Height=400
    // After fix: LeftEdge=0 accepted (was defaulting to 50 due to > 0 check)
    //            TopEdge=0 accepted (was defaulting to 30 due to > 0 check)
    //            Height clamped from 400 to 256 (screen height)
    //            Width=320 fits within 640, so unchanged
    EXPECT_EQ(window_info.x, 0) << "LeftEdge=0 should be honored, not defaulted to 50";
    EXPECT_EQ(window_info.y, 0) << "TopEdge=0 should be honored, not defaulted to 30";
    EXPECT_LE(window_info.y + window_info.height, 256) 
        << "Window bottom should not extend below screen (256 lines)";
    EXPECT_EQ(window_info.width, 320) << "Width=320 should be preserved";
}

TEST_F(FileReqTest, CancelButton) {
    ASSERT_TRUE(ClickGadgetID(GID_CANCEL));
    ASSERT_TRUE(lxa_wait_exit(5000)) << "Program should exit after Cancel button";
    EXPECT_EQ(GetOutput().find("PATH="), std::string::npos) << GetOutput();
}

// The program does not ask for ASLFR_DoMultiSelect: AmigaOS 3.1 leaves
// fr_NumArgs 0 then (golden AslFile/interactive-aslfile).
TEST_F(FileReqTest, SelectWithTheMouse) {
    lxa_gadget_info_t list;

    ASSERT_TRUE(FindGadget(GID_LIST, &list));
    ClearOutput();
    Click(window_info.x + list.left + 30, window_info.y + list.top + 5);    // the first file
    RunFrames(10);
    ASSERT_TRUE(ClickGadgetID(GID_OK));
    ASSERT_TRUE(lxa_wait_exit(5000));

    std::string output = GetOutput();
    // which library is the first depends on the installation; asl.library is
    // the initial name
    EXPECT_NE(output.find("PATH=libs:  FILE="), std::string::npos) << output;
    EXPECT_NE(output.find(".library\n"), std::string::npos) << output;
    EXPECT_EQ(output.find("FILE=asl.library"), std::string::npos) << output;
    EXPECT_NE(output.find("NUMARGS=0"), std::string::npos) << output;
}

TEST_F(FileReqTest, TypedDrawerAndName) {
    ClearOutput();
    ASSERT_TRUE(ClickGadgetID(GID_DRAWER));
    PressKey(0x32, 0x80);                   // Amiga-X clears the field
    TypeString("SYS:\n");                   // read; File has the keyboard now
    RunFrames(20);
    PressKey(0x32, 0x80);
    TypeString("typed.name\n");
    ASSERT_TRUE(lxa_wait_exit(5000)) << "Return in the File field ends the requester";

    std::string output = GetOutput();
    EXPECT_NE(output.find("PATH=SYS:  FILE=typed.name"), std::string::npos) << output;
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
