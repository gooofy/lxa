/**
 * console_gtest.cpp - Google Test suite for console.device
 */

#include "lxa_test.h"
#include <sys/time.h>

using namespace lxa::testing;

#define RAWKEY_A 0x20
#define RAWKEY_UP 0x4C
#define RAWKEY_DOWN 0x4D
#define RAWKEY_RIGHT 0x4E
#define RAWKEY_LEFT 0x4F

class ConsoleTest : public LxaUITest {
protected:
    void SetUp() override {
        LxaUITest::SetUp();
    }

    bool WaitForOutputContains(const char* marker, int timeout_ms = 5000) {
        EmuDeadline deadline(timeout_ms);

        while (true) {
            RunCyclesWithVBlank(1);

            std::string output = GetOutput();
            if (output.find(marker) != std::string::npos) {
                return true;
            }

            if (deadline.Expired()) {
                return false;
            }
        }
    }

    void SlowTypeString(const char* str, int settle_vblanks = 3) {
        char ch[2] = {0, 0};

        while (*str) {
            ch[0] = *str++;
            TypeString(ch);
            RunCyclesWithVBlank(settle_vblanks);
        }
    }

    void RunConsoleTest(const char* name, int timeout_ms = 10000) {
        std::string path = "SYS:Tests/Console/" + std::string(name);
        int result = lxa_load_program(path.c_str(), "");
        ASSERT_EQ(result, 0) << "Failed to load program " << path;
        
        // Some tests need interaction
        if (strcmp(name, "kp2_test") == 0) {
            ASSERT_TRUE(WaitForWindows(1, 5000));

            ASSERT_TRUE(WaitForOutputContains("Injecting '1', '0', '0', Return", 8000));

            SlowTypeString("100\n");
            RunCyclesWithVBlank(20);
        } else if (strcmp(name, "input_inject") == 0 || strcmp(name, "input_console") == 0) {
            ASSERT_TRUE(WaitForWindows(1, 5000));

            const char* wait_marker = (strcmp(name, "input_inject") == 0)
                ? "Waiting for RAWKEY" : "Waiting for input";

            ASSERT_TRUE(WaitForOutputContains(wait_marker, 8000))
                << "Program did not print '" << wait_marker << "' within timeout";

            RunCyclesWithVBlank(10);

            if (strcmp(name, "input_inject") == 0) {
                SlowTypeString("ABC");
            } else {
                bool delivered = false;

                for (int attempt = 0; attempt < 3 && !delivered; ++attempt) {
                    SlowTypeString("A\n");
                    RunCyclesWithVBlank(20);
                    delivered = WaitForOutputContains("PASS", 3000);
                }
            }
            RunCyclesWithVBlank(20);
        } else if (strcmp(name, "raw_events_unit") == 0) {
            ASSERT_TRUE(WaitForWindows(1, 5000));
            lxa_window_info_t window_info;

            ASSERT_TRUE(GetWindowInfo(0, &window_info));
            ASSERT_TRUE(WaitForWindowDrawn(0, 5000));
            WaitForEventLoop(100, 10000);

            ASSERT_TRUE(WaitForOutputContains("Waiting for special key report", 12000));
            RunCyclesWithVBlank(30, 50000);
            PressKey(RAWKEY_UP, 0);
            ASSERT_TRUE(WaitForOutputContains("OK: special key report returned expected sequence", 12000));

            ASSERT_TRUE(WaitForOutputContains("Waiting for raw special-key report", 12000));
            RunCyclesWithVBlank(30, 50000);
            PressKey(RAWKEY_UP, 0);
            ASSERT_TRUE(WaitForOutputContains("OK: raw special key report returned compatible sequence", 12000));

            ASSERT_TRUE(WaitForOutputContains("Waiting for RAWKEY report", 12000));
            RunCyclesWithVBlank(30, 50000);
            PressKey(RAWKEY_A, 0);
            ASSERT_TRUE(WaitForOutputContains("OK: raw key report returned expected prefix", 12000));

            ASSERT_TRUE(WaitForOutputContains("Waiting for raw mouse-button report", 12000));
            RunCyclesWithVBlank(30, 50000);
            Click(window_info.x + 40, window_info.y + 40);
            ASSERT_TRUE(WaitForOutputContains("OK: raw mouse-button report returned expected prefix", 12000));

            ASSERT_TRUE(WaitForOutputContains("Waiting for raw gadget-down report", 12000));
            RunCyclesWithVBlank(30, 50000);
            Click(window_info.x + 95, window_info.y + 28);
            ASSERT_TRUE(WaitForOutputContains("OK: raw gadget-down report returned expected prefix", 12000));

            ASSERT_TRUE(WaitForOutputContains("size-window raw event report: class 12 subclass 0 code 0 x;y = window", 12000));

            ASSERT_TRUE(WaitForOutputContains("Waiting for ASCII after raw reset", 12000));
            RunCyclesWithVBlank(30, 50000);
            PressKey(RAWKEY_A, 0);
            ASSERT_TRUE(WaitForOutputContains("OK: raw event reset restored ASCII stream", 12000));
        } else if (strcmp(name, "keymap_unit") == 0) {
            ASSERT_TRUE(WaitForOutputContains("Waiting for remapped input", 8000));
            RunCyclesWithVBlank(10);
            PressKey(RAWKEY_A, 0);
            RunCyclesWithVBlank(20);
        } else if (strcmp(name, "scrollback_unit") == 0) {
            ASSERT_TRUE(WaitForWindows(1, 5000));

            ASSERT_TRUE(WaitForOutputContains("Waiting for scrollback position 1", 8000));
            RunCyclesWithVBlank(20);

            ASSERT_TRUE(WaitForOutputContains("Waiting for scrollback position 0", 8000));
            RunCyclesWithVBlank(20);
        } else if (strcmp(name, "con_handler") == 0) {
            ASSERT_TRUE(WaitForWindows(1, 5000));

            ASSERT_TRUE(WaitForOutputContains("Injecting 'test' + Return", 8000));

            RunCyclesWithVBlank(10);
            SlowTypeString("test\n");
            RunCyclesWithVBlank(30);
        } else if (strcmp(name, "setmode") == 0) {
            ASSERT_TRUE(WaitForWindows(1, 5000));

            ASSERT_TRUE(WaitForOutputContains("Waiting for RAW input: a", 8000));
            RunCyclesWithVBlank(10);
            SlowTypeString("a");
            RunCyclesWithVBlank(20);

            ASSERT_TRUE(WaitForOutputContains("Waiting for RAW input after CON mode: b", 8000));
            RunCyclesWithVBlank(10);
            SlowTypeString("b");
            RunCyclesWithVBlank(30);
        }
        
        lxa_run_until_exit(timeout_ms);
        
        std::string output = GetOutput();
        if (output.find("FAIL") != std::string::npos) {
            SCOPED_TRACE("Test Output:\n" + output);
        }

        EXPECT_NE(output.find("PASS"), std::string::npos) << "Test " << name << " did not report success";
    }

    /* drag drag_write's window up and down in every frame, `rows' steps of
     * three pixels; that and the frames before the button goes down decide
     * how the drag meets the program.  These three all hung when input was
     * handled with the console unit locked. */
    void DragWhileWriting(int rows, int lead) {
        const int x = 100, y = 64;

        ASSERT_EQ(lxa_load_program("SYS:Tests/Console/drag_write", ""), 0);
        ASSERT_TRUE(WaitForOutputContains("ready", 8000));
        lxa_inject_mouse(x, y, 0, LXA_EVENT_MOUSEMOVE);
        RunFrames(lead);
        lxa_inject_mouse(x, y, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEBUTTON);
        RunFrames(2);
        for (int i = 0; i < 400 && lxa_is_running(); i++) {
            lxa_inject_mouse(x + (i % 2) * 3, y + (i % rows) * 3, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEMOVE);
            RunFrames(1);
        }
        lxa_inject_mouse(x, y, 0, LXA_EVENT_MOUSEBUTTON);

        /* emulated time: 150 rounds take some 10 s, a deadlock forever */
        EXPECT_EQ(lxa_run_until_exit(30000), 0) << "deadlock";
        EXPECT_NE(GetOutput().find("PASS"), std::string::npos) << GetOutput();
    }
};

TEST_F(ConsoleTest, DragWhileWriting7) { DragWhileWriting(7, 3); }
TEST_F(ConsoleTest, DragWhileWriting20) { DragWhileWriting(20, 2); }
TEST_F(ConsoleTest, DragWhileWriting23) { DragWhileWriting(23, 3); }
TEST_F(ConsoleTest, CSICursor) { RunConsoleTest("csi_cursor"); }
TEST_F(ConsoleTest, CSIUnit) { RunConsoleTest("csi_unit"); }
TEST_F(ConsoleTest, SGRUnit) { RunConsoleTest("sgr_unit"); }
TEST_F(ConsoleTest, RawEventsUnit) { RunConsoleTest("raw_events_unit"); }
TEST_F(ConsoleTest, ScrollbackUnit) { RunConsoleTest("scrollback_unit"); }
TEST_F(ConsoleTest, CloseOrder) { RunConsoleTest("close_order"); }
TEST_F(ConsoleTest, KeymapUnit) { RunConsoleTest("keymap_unit"); }
TEST_F(ConsoleTest, ConsoleAsync) {
    int result = RunProgram("SYS:Tests/Devices/ConsoleAsync");
    EXPECT_EQ(result, 0);
    std::string output = GetOutput();
    EXPECT_NE(output.find("PASS"), std::string::npos);
}
TEST_F(ConsoleTest, ConHandler) { RunConsoleTest("con_handler"); }
TEST_F(ConsoleTest, ConRepair) { RunConsoleTest("ConRepair"); }
TEST_F(ConsoleTest, SetMode) { RunConsoleTest("setmode"); }

// Task S24: what console output takes, on the virtual clock.  `now` was measured with it
// (the limit is a quarter more), `amigaos` on AmigaOS 3.1 with the same program.
TEST_F(ConsoleTest, TextSpeed) {
    static const struct { const char *name; int now, amigaos; } cases[] = {
        { "lines", 291, 1093 }, { "raw", 293, 1070 }, { "colours", 328, 1086 }, { "bold", 1040, 1581 },
        { "empty", 127, 195 }, { "short", 155, 845 }, { "characters", 932, 3661 }, { "text", 304, 388 },
        { "letters", 27, 92 },
    };
    ASSERT_EQ(RunProgram("SYS:Tests/Console/textspeed", "", 60000), 0) << GetOutput();
    std::string output = "\n" + GetOutput();
    for (const auto &c : cases) {
        size_t at = output.find("\n" + std::string(c.name) + ": ");
        ASSERT_NE(at, std::string::npos) << c.name << " is missing in" << output;
        int ms = atoi(output.c_str() + at + strlen(c.name) + 3);
        EXPECT_GT(ms, 0) << c.name;
        EXPECT_LE(ms, c.now + c.now / 4) << c.name << ": milliseconds; AmigaOS 3.1 takes " << c.amigaos;
    }
}

// Phase 294: the same for fonts of 1 to 8 planes; `before` is how long the routine took
// that drew them pixel by pixel, until then.
TEST_F(ConsoleTest, ColorTextSpeed) {
    static const struct { const char *mode; struct { int now, before, amigaos; } planes[8]; } cases[] = {
        { "JAM1", { { 108, 749, 137 }, { 133, 814, 229 }, { 158, 880, 332 }, { 183, 945, 412 },
            { 207, 1011, 506 }, { 232, 1076, 594 }, { 257, 1142, 685 }, { 282, 1207, 777 } } },
        { "JAM2", { { 92, 1336, 138 }, { 112, 1402, 229 }, { 132, 1468, 314 }, { 152, 1533, 405 },
            { 171, 1599, 497 }, { 191, 1664, 587 }, { 211, 1729, 684 }, { 230, 1794, 770 } } },
        { "INVERSVID", { { 147, 749, 145 }, { 166, 814, 237 }, { 186, 880, 324 }, { 206, 945, 414 },
            { 226, 1011, 515 }, { 246, 1076, 596 }, { 265, 1141, 688 }, { 283, 1207, 781 } } },
        { "letters", { { 197, 253, 639 }, { 227, 275, 665 }, { 257, 297, 694 }, { 287, 319, 733 },
            { 317, 341, 757 }, { 348, 362, 786 }, { 378, 384, 819 }, { 408, 406, 847 } } },
    };
    ASSERT_EQ(RunProgram("SYS:Tests/Console/colorspeed", "", 60000), 0) << GetOutput();
    std::string output = "\n" + GetOutput();
    for (const auto &c : cases)
        for (int p = 0; p < 8; p++) {
            std::string name = std::string(c.mode) + " " + std::to_string(p + 1) + ": ";
            size_t at = output.find("\n" + name);
            ASSERT_NE(at, std::string::npos) << name << " is missing in" << output;
            int ms = atoi(output.c_str() + at + 1 + name.size());
            EXPECT_GT(ms, 0) << name;
            EXPECT_LE(ms, c.planes[p].now + c.planes[p].now / 10)
                << name << "milliseconds; before " << c.planes[p].before << ", AmigaOS 3.1 " << c.planes[p].amigaos;
        }
}
TEST_F(ConsoleTest, KP2Test) { RunConsoleTest("kp2_test"); }
TEST_F(ConsoleTest, InputInject) { RunConsoleTest("input_inject"); }
TEST_F(ConsoleTest, InputConsole) { RunConsoleTest("input_console"); }

TEST_F(ConsoleTest, ConsoleAdvanced) {
    int result = RunProgram("SYS:Tests/ConsoleAdvanced/console_advanced");
    EXPECT_EQ(result, 0);
    std::string output = GetOutput();
    EXPECT_NE(output.find("PASS"), std::string::npos);
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
