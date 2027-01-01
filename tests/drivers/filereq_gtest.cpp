/**
 * filereq_gtest.cpp - asl.library's file requester
 *
 * FileReq (samples/asl) asks for a file in C: and prints the choice;
 * Tests/Gallery/AslFile takes more options.
 */

#include "lxa_test.h"

using namespace lxa::testing;

// the gadget IDs of AmigaOS 3.1's requester
enum { GID_OK = 1, GID_CANCEL = 2, GID_PARENT = 5, GID_VOLUMES = 6, GID_DRAWER = 9, GID_LIST = 12 };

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
        Click(g.left + g.width / 2, g.top + g.height / 2);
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
    // FileReq asks for LeftEdge=0, TopEdge=0, Width=344, Height=300
    // After fix: LeftEdge=0 accepted (was defaulting to 50 due to > 0 check)
    //            TopEdge=0 accepted (was defaulting to 30 due to > 0 check)
    //            Height clamped from 300 to 256 (screen height)
    //            Width=344 fits within 640, so unchanged
    EXPECT_EQ(window_info.x, 0) << "LeftEdge=0 should be honored, not defaulted to 50";
    EXPECT_EQ(window_info.y, 0) << "TopEdge=0 should be honored, not defaulted to 30";
    EXPECT_LE(window_info.y + window_info.height, 256) 
        << "Window bottom should not extend below screen (256 lines)";
    EXPECT_EQ(window_info.width, 344) << "Width=344 should be preserved";
}

TEST_F(FileReqTest, CancelButton) {
    ASSERT_TRUE(ClickGadgetID(GID_CANCEL));
    ASSERT_TRUE(lxa_wait_exit(5000)) << "Program should exit after Cancel button";
    EXPECT_EQ(GetOutput(), "nothing chosen\n");
}

// The program does not ask for ASLFR_DoMultiSelect: AmigaOS 3.1 leaves
// fr_NumArgs 0 then (golden AslFile/interactive-aslfile).
TEST_F(FileReqTest, SelectWithTheMouse) {
    lxa_gadget_info_t list;

    ASSERT_TRUE(FindGadget(GID_LIST, &list));
    ClearOutput();
    Click(list.left + 30, list.top + 5);    // the first file
    RunFrames(10);
    ASSERT_TRUE(ClickGadgetID(GID_OK));
    ASSERT_TRUE(lxa_wait_exit(5000));

    std::string output = GetOutput();
    // which command is the first depends on the installation; Type is the
    // initial name
    EXPECT_NE(output.find("drawer [C:] file ["), std::string::npos) << output;
    EXPECT_NE(output.find("] args 0\n"), std::string::npos) << output;
    EXPECT_EQ(output.find("file []"), std::string::npos) << output;
    EXPECT_EQ(output.find("file [Type]"), std::string::npos) << output;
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
    EXPECT_NE(output.find("drawer [SYS:] file [typed.name]"), std::string::npos) << output;
}

// A click on a button that Intuition gets before the requester has seen its new
// size: the message names a gadget that the new layout replaces.  AmigaOS 3.1
// takes any button for the one clicked then, or crashes; here the click counts.
class FileReqResizeTest : public FileReqTest, public ::testing::WithParamInterface<int> {
protected:
    FileReqResizeTest() {
        config.rootless = false;        // the window as large as the Amiga's
    }

    void SetUp() override {
        LxaUITest::SetUp();
        ASSERT_EQ(lxa_load_program("SYS:Tests/Gallery/AslFile", "dRAM:AslTest/Drawer fname w300 h150"), 0);
        ASSERT_TRUE(WaitForWindows(1, 20000));
        ASSERT_TRUE(GetWindowInfo(0, &window_info));
        RunFrames(60);
    }

    // what the program prints after the request; "" while it still runs
    std::string Result() {
        std::string output = GetOutput();
        size_t at = output.find("request 1:");

        return at == std::string::npos ? "" : output.substr(at);
    }

    void Mouse(int x, int y, int buttons, int type) {
        ASSERT_TRUE(lxa_inject_mouse(x, y, buttons, type));
    }

    // GetParam(): the frames between the size gadget's release and the click
    void ResizeAndClick(int id) {
        lxa_gadget_info_t g;
        int x = window_info.x + window_info.width - 6, y = window_info.y + window_info.height - 4;

        ASSERT_TRUE(FindGadget(id, &g));
        Mouse(x, y, 0, LXA_EVENT_MOUSEMOVE);
        Mouse(x, y, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEBUTTON);
        Mouse(x + 40, y, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEMOVE);
        Mouse(x + 40, y, 0, LXA_EVENT_MOUSEBUTTON);
        if (GetParam())
            RunFrames(GetParam());
        x = g.left + g.width / 2;
        y = g.top + g.height / 2;
        Mouse(x, y, 0, LXA_EVENT_MOUSEMOVE);
        Mouse(x, y, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEBUTTON);
        Mouse(x, y, 0, LXA_EVENT_MOUSEBUTTON);
        RunFrames(60);
    }

    void ExpectNewWidth() {
        lxa_window_info_t w;

        ASSERT_TRUE(GetWindowInfo(0, &w));
        EXPECT_EQ(w.width, window_info.width + 40);
    }
};

TEST_P(FileReqResizeTest, Cancel) {
    ResizeAndClick(GID_CANCEL);
    EXPECT_NE(Result().find("result=0"), std::string::npos) << "Cancel: " << Result();
}

TEST_P(FileReqResizeTest, OK) {
    ResizeAndClick(GID_OK);
    EXPECT_NE(Result().find("result=1"), std::string::npos) << "OK: " << Result();
    EXPECT_NE(Result().find("fr_File=[name] fr_Drawer=[RAM:AslTest/Drawer]"), std::string::npos) << Result();
}

TEST_P(FileReqResizeTest, Parent) {
    ResizeAndClick(GID_PARENT);
    ExpectNewWidth();
    ASSERT_TRUE(ClickGadgetID(GID_OK));
    RunFrames(20);
    EXPECT_NE(Result().find("fr_File=[name] fr_Drawer=[RAM:AslTest]"), std::string::npos) << Result();
}

TEST_P(FileReqResizeTest, Volumes) {
    lxa_gadget_info_t list;

    ResizeAndClick(GID_VOLUMES);
    ExpectNewWidth();
    ASSERT_TRUE(FindGadget(GID_LIST, &list));
    Click(list.left + 30, list.top + 5);    // enters the first volume
    RunFrames(60);
    ASSERT_TRUE(ClickGadgetID(GID_OK));
    RunFrames(20);
    EXPECT_NE(Result().find(":] fr_Pattern"), std::string::npos) << Result();
}

class FileReqTextTest : public FileReqTest {
protected:
    std::vector<std::string> texts;

    void Start(const char *args) {
        lxa_set_text_hook([](const char *s, int n, int, int, void *ud) {
            static_cast<std::vector<std::string> *>(ud)->push_back(std::string(s, n));
        }, &texts);
        ASSERT_EQ(lxa_load_program("SYS:Tests/Gallery/AslFile", args), 0);
        ASSERT_TRUE(WaitForWindows(1, 60000));
    }

    void SetUp() override {
        LxaUITest::SetUp();
    }

    void TearDown() override {
        lxa_clear_text_hook();
        LxaUITest::TearDown();
    }

    bool Seen(const char *what) {
        for (const std::string &t : texts)
            if (t.find(what) != std::string::npos)
                return true;
        return false;
    }
};

// at once, not after the last entry
TEST_F(FileReqTextTest, CancelWhileReading) {
    lxa_gadget_info_t g;

    Start("dRAM:AslTest/many m300");

    for (int i = 0; i < 50 && !FindGadget(GID_CANCEL, &g); i++)
        RunFrames(1);
    ASSERT_TRUE(ClickGadgetID(GID_CANCEL));
    RunFrames(5);
    EXPECT_NE(GetOutput().find("request 1: result=0"), std::string::npos) << GetOutput();
    EXPECT_FALSE(Seen("entry")) << "the drawer had been read already: nothing was tested";
}

// ExNext() fails before the end of the drawer (LXA_TRACE_INJECT makes its first
// DOSTRUE a 0): the user hears that something is missing.
class FileReqReadErrorTest : public FileReqTextTest {
protected:
    void SetUp() override {
        setenv("LXA_TRACE_INJECT", "dos.library:-108:1", 1);
        FileReqTextTest::SetUp();
        unsetenv("LXA_TRACE_INJECT");
        ASSERT_TRUE(lxa_trace_start("dos.library:-108", "/dev/null"));
    }

    void TearDown() override {
        lxa_trace_stop();
        FileReqTextTest::TearDown();
    }
};

TEST_F(FileReqReadErrorTest, IncompleteListIsReported) {
    Start("dRAM:AslTest");
    RunFrames(60);
    EXPECT_TRUE(Seen("The list is not complete:"));
}

INSTANTIATE_TEST_SUITE_P(FramesLater, FileReqResizeTest, ::testing::Values(0, 1, 2, 3));

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
