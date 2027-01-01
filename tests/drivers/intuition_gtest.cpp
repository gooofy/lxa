/**
 * intuition_gtest.cpp - Google Test suite for Intuition library functions
 */

#include "lxa_test.h"

using namespace lxa::testing;

class IntuitionTest : public LxaUITest {
protected:
    void SetUp() override {
        LxaUITest::SetUp();
    }

    void RunIntuitionTest(const char* name, int timeout_ms = 5000) {
        std::string path = "SYS:Tests/Intuition/" + std::string(name);
        int result = lxa_load_program(path.c_str(), "");
        ASSERT_EQ(result, 0) << "Failed to load program " << path;
        
        // Some tests are interactive and need clicks
        if (strcmp(name, "MenuSelect") == 0) {
            ASSERT_TRUE(WaitForWindows(1, 5000));
            ASSERT_TRUE(GetWindowInfo(0, &window_info));
            
            // Wait for program to reach Test 3
            char buffer[16384];
            while (true) {
                lxa_run_cycles(10000);
                lxa_get_output(buffer, sizeof(buffer));
                if (strstr(buffer, "--- Test 3: Simulate menu selection")) break;
            }
            
            // Menu bar is at the top of the screen
            // File menu title is at LeftEdge=5, Width=50. BeatX=0.
            // On custom screen, BarHBorder is usually 0 if not specified.
            int barX = 5 + 25; 
            int barY = 5;
            
            // RMB Down
            lxa_inject_mouse(barX, barY, LXA_MOUSE_RIGHT, LXA_EVENT_MOUSEBUTTON);
            RunCyclesWithVBlank(20);
            
            // Move to Open item (menu 0, item 0)
            // BarHeight is usually 11. Item 1 is at TopEdge=0, Height=10.
            int itemX = 5 + 40; // BeatX+Width/2
            int itemY = 11 + 1 + 5; // BarHeight + 1 + TopEdge + Height/2
            lxa_inject_mouse(itemX, itemY, LXA_MOUSE_RIGHT, LXA_EVENT_MOUSEMOVE);
            RunCyclesWithVBlank(20);
            
            // RMB Up (Selects item)
            lxa_inject_mouse(itemX, itemY, 0, LXA_EVENT_MOUSEBUTTON);
            RunCyclesWithVBlank(20);
        } else if (strcmp(name, "Validation") == 0) {
            // Wait for window
            ASSERT_TRUE(WaitForWindows(1, 5000));
            ASSERT_TRUE(GetWindowInfo(0, &window_info));
            
            // Check window size
            EXPECT_EQ(window_info.width, 300);
            EXPECT_EQ(window_info.height, 150);
            
            // Check screen info
            lxa_screen_info_t screen_info;
            ASSERT_TRUE(lxa_get_screen_info(&screen_info));
            EXPECT_EQ(screen_info.width, 640);
            EXPECT_EQ(screen_info.height, 200);
            EXPECT_EQ(screen_info.depth, 2);
            
            // Wait for the Amiga program to finish drawing content.
            // The program prints "OK: Content rendered" after RectFill/Text.
            // We must wait for this before checking pixels, because OpenWindow()
            // may take variable amounts of CPU cycles (e.g. creating system gadgets).
            char buffer[16384];
            while (true) {
                lxa_run_cycles(500);
                lxa_get_output(buffer, sizeof(buffer));
                if (strstr(buffer, "OK: Content rendered")) break;
            }
            
            // Flush display to convert planar bitmap to chunky pixels WITHOUT
            // running more Amiga cycles (which would let the program close the
            // screen before we can check the pixels).
            lxa_flush_display();
            EXPECT_GT(lxa_get_content_pixels(), 0) << "Expected some rendered content";
        } else if (strcmp(name, "DisplayAlert") == 0) {
            /* DisplayAlert() blocks until a mouse button answers it */
            static const struct { const char *ready; int button; } alerts[] = {
                { "READY: alert 1", LXA_MOUSE_LEFT },
                { "READY: alert 2", LXA_MOUSE_RIGHT },
                { "READY: alert 3", LXA_MOUSE_LEFT },
                { "READY: gadget", LXA_MOUSE_LEFT },     /* held, released in the alert */
                { "READY: alert 4", LXA_MOUSE_RIGHT },
            };
            char buffer[16384];
            for (const auto &a : alerts) {
                for (int i = 0; i < 2000; i++) {
                    lxa_run_cycles(10000);
                    lxa_get_output(buffer, sizeof(buffer));
                    if (strstr(buffer, a.ready)) break;
                }
                ASSERT_NE(strstr(buffer, a.ready), nullptr) << "no " << a.ready;
                RunCyclesWithVBlank(5, 50000);
                lxa_inject_mouse(100, 60, a.button, LXA_EVENT_MOUSEBUTTON);
                RunCyclesWithVBlank(5, 50000);
                if (strstr(a.ready, "gadget"))
                    RunFrames(10);
                lxa_inject_mouse(100, 60, 0, LXA_EVENT_MOUSEBUTTON);
                RunCyclesWithVBlank(5, 50000);
            }
        } else if (strcmp(name, "IDCMPDeltaMove") == 0) {
            ASSERT_TRUE(WaitForWindows(1, 5000));
            ASSERT_TRUE(GetWindowInfo(0, &window_info));

            /* Wait for the m68k program to be ready for mouse injection */
            char buffer[16384];
            while (true) {
                lxa_run_cycles(10000);
                lxa_get_output(buffer, sizeof(buffer));
                if (strstr(buffer, "READY: inject mouse moves")) break;
            }

            /* First establish a baseline position so the delta calculation
             * has a valid "previous" reference */
            int baseX = window_info.x + 100;
            int baseY = window_info.y + 50;
            lxa_inject_mouse(baseX, baseY, 0, LXA_EVENT_MOUSEMOVE);
            RunCyclesWithVBlank(10, 50000);

            /* Now move by a known delta (+10, +5) */
            lxa_inject_mouse(baseX + 10, baseY + 5, 0, LXA_EVENT_MOUSEMOVE);
            RunCyclesWithVBlank(20, 50000);

            /* Wait for "READY: inject absolute moves" for Test 2 */
            while (true) {
                lxa_run_cycles(10000);
                lxa_get_output(buffer, sizeof(buffer));
                if (strstr(buffer, "READY: inject absolute moves")) break;
            }

            /* Inject another move for absolute mode */
            lxa_inject_mouse(baseX + 30, baseY + 20, 0, LXA_EVENT_MOUSEMOVE);
            RunCyclesWithVBlank(20, 50000);
        } else if (strcmp(name, "IDCMPSizeVerify") == 0) {
            ASSERT_TRUE(WaitForWindows(1, 5000));
            ASSERT_TRUE(GetWindowInfo(0, &window_info));

            /* Wait for the m68k program to be ready */
            char buffer[16384];
            while (true) {
                lxa_run_cycles(10000);
                lxa_get_output(buffer, sizeof(buffer));
                if (strstr(buffer, "READY: click sizing gadget")) break;
            }

            /* Click+drag the sizing gadget (bottom-right corner).
             * SIZEBBOTTOM means the gadget is at the bottom edge. */
            int sizeX = window_info.x + window_info.width - 5;
            int sizeY = window_info.y + window_info.height - 5;

            /* LMB down on the size gadget triggers SIZEVERIFY */
            lxa_inject_mouse(sizeX, sizeY, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEBUTTON);
            RunCyclesWithVBlank(20, 50000);

            /* Drag slightly to trigger the resize */
            lxa_inject_mouse(sizeX + 10, sizeY + 10, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEMOVE);
            RunCyclesWithVBlank(10, 50000);

            /* Release */
            lxa_inject_mouse(sizeX + 10, sizeY + 10, 0, LXA_EVENT_MOUSEBUTTON);
            RunCyclesWithVBlank(20, 50000);

            /* Wait for Test 2 ready */
            while (true) {
                lxa_run_cycles(10000);
                lxa_get_output(buffer, sizeof(buffer));
                if (strstr(buffer, "READY: click sizing gadget again")) break;
            }

            /* Click size gadget again — should NOT produce SIZEVERIFY */
            sizeX = window_info.x + window_info.width - 5;
            sizeY = window_info.y + window_info.height - 5;
            lxa_inject_mouse(sizeX, sizeY, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEBUTTON);
            RunCyclesWithVBlank(20, 50000);
            lxa_inject_mouse(sizeX + 5, sizeY + 5, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEMOVE);
            RunCyclesWithVBlank(10, 50000);
            lxa_inject_mouse(sizeX + 5, sizeY + 5, 0, LXA_EVENT_MOUSEBUTTON);
            RunCyclesWithVBlank(20, 50000);
        } else if (strcmp(name, "IDCMPMenuVerify") == 0) {
            ASSERT_TRUE(WaitForWindows(1, 5000));
            ASSERT_TRUE(GetWindowInfo(0, &window_info));

            /* Wait for the m68k program to be ready */
            char buffer[16384];
            while (true) {
                lxa_run_cycles(10000);
                lxa_get_output(buffer, sizeof(buffer));
                if (strstr(buffer, "READY: press RMB")) break;
            }

            /* RMB press at the menu bar area to trigger MENUVERIFY */
            int menuX = window_info.x + 30;
            int menuY = 5;  /* menu bar is at top of screen */
            lxa_inject_mouse(menuX, menuY, LXA_MOUSE_RIGHT, LXA_EVENT_MOUSEBUTTON);
            RunCyclesWithVBlank(20, 50000);

            /* Release RMB to dismiss menu */
            lxa_inject_mouse(menuX, menuY, 0, LXA_EVENT_MOUSEBUTTON);
            RunCyclesWithVBlank(20, 50000);
        } else if (strcmp(name, "ScreenManipulation") == 0) {
            timeout_ms = 10000;
        } else if (strcmp(name, "WindowManipulation") == 0) {
            timeout_ms = 30000;  /* waits for deferred window operations */
        }
        
        lxa_run_until_exit(timeout_ms);
        
        std::string output = GetOutput();
        
        if (result != 0 || output.find("FAIL:") != std::string::npos) {
            SCOPED_TRACE("Test Output:\n" + output);
        }

        EXPECT_EQ(result, 0) << "Test " << name << " exited with non-zero code";
        
        bool passed = (output.find("PASS") != std::string::npos) || 
                      (output.find("SUCCESS") != std::string::npos) ||
                      (output.find("All tests passed!") != std::string::npos) ||
                      (output.find("All gadget class tests passed!") != std::string::npos) ||
                      (output.find("All Tests Completed") != std::string::npos) ||
                      (output.find("Done.") != std::string::npos);
        
        EXPECT_TRUE(passed) << "Test " << name << " did not report success";
    }
};

class DrawingHelpersDriverTest : public LxaUITest {
protected:
    void SetUp() override {
        config.rootless = false;
        LxaUITest::SetUp();
        ASSERT_EQ(lxa_load_program("SYS:Tests/Intuition/DrawingHelpers", ""), 0);
        ASSERT_TRUE(WaitForWindows(1, 5000));
        ASSERT_TRUE(GetWindowInfo(0, &window_info));
        /* Do NOT call WaitForEventLoop here — this is a linear program
         * that draws, pauses, and exits.  With LOG_INFO the program runs
         * so fast that a large cycle budget causes it to reach CloseScreen
         * before we can read pixels. */
    }
};

class RequesterBasicDriverTest : public LxaUITest {
protected:
    void SetUp() override {
        LxaUITest::SetUp();
        ASSERT_EQ(lxa_load_program("SYS:Tests/Intuition/RequesterBasic", ""), 0);
        ASSERT_TRUE(WaitForWindows(1, 5000));
        WaitForEventLoop(100, 10000);
    }
};

/* What must not stop input.device for good while menus are shown (the rules of
 * a menu session: lxa_intuition.c).  The seeds are of the random order. */
class MenuSessionTest : public LxaUITest, public ::testing::WithParamInterface<int> {
protected:
    void Run(const char *program, const char *args, const char *last) {
        int result = RunProgram((std::string("SYS:Tests/Intuition/") + program).c_str(), args, 60000);
        std::string output = GetOutput();

        EXPECT_EQ(result, 0) << output;
        EXPECT_NE(output.find(last), std::string::npos) << output;
        EXPECT_EQ(output.find("FAIL:"), std::string::npos) << output;
    }
};

TEST_F(MenuSessionTest, Refresh) {
    Run("MenuRefresh", "", "PASS: the end");
}

TEST_P(MenuSessionTest, Stress) {
    Run("MenuStress", (std::to_string(GetParam()) + " 20").c_str(), "PASS: menus afterwards");
}

TEST_P(MenuSessionTest, Screens) {
    Run("ScreenStress", std::to_string(GetParam()).c_str(), "PASS: menus afterwards");
}

TEST_P(MenuSessionTest, ScreensWithoutMenus) {
    Run("ScreenStress", (std::to_string(GetParam()) + " nomenu").c_str(), "PASS: menus afterwards");
}

/* two more tasks draw all the time; no round takes longer than 5 seconds */
TEST_P(MenuSessionTest, ScreensAndDrawing) {
    Run("ScreenStress", (std::to_string(GetParam()) + " draw 250").c_str(), "PASS: menus afterwards");
}

INSTANTIATE_TEST_SUITE_P(Seeds, MenuSessionTest, ::testing::Range(1, 9));

/* The user drags and sizes windows with a frame, which needs a screen shown as a
 * whole. */
class DragTest : public MenuSessionTest {
protected:
    void SetUp() override {
        config.rootless = false;
        MenuSessionTest::SetUp();
    }
};

TEST_P(DragTest, Stress) {
    Run("DragStress", std::to_string(GetParam()).c_str(), "PASS: the end");
}

/* drags the window of Tests/Intuition/DragTap to the upper left with the mouse */
static const char *kDragTap = "SYS:Tests/Intuition/DragTap";

class DragTapTest : public DragTest {
protected:
    void Drag(const char *args) {
        ASSERT_EQ(lxa_load_program(kDragTap, args), 0);
        for (int i = 0; i < 200 && GetOutput().find("READY 20,60") == std::string::npos; i++)
            RunFrames(1);
        ASSERT_NE(GetOutput().find("READY 20,60"), std::string::npos) << GetOutput();
        lxa_inject_mouse(60, 63, 0, LXA_EVENT_MOUSEMOVE);
        RunFrames(2);
        lxa_inject_mouse(60, 63, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEBUTTON);
        RunFrames(2);
        lxa_inject_mouse(5, 1, LXA_MOUSE_LEFT, LXA_EVENT_MOUSEMOVE);
        RunFrames(2);
        lxa_inject_mouse(5, 1, 0, LXA_EVENT_MOUSEBUTTON);
        ASSERT_EQ(lxa_run_until_exit(5000), 0) << GetOutput();
    }
};

/* the window stops at the screen's edge and the pointer with it, but handlers
 * ahead of Intuition see where the mouse wants to go */
TEST_F(DragTapTest, HandlersSeeTheMouse) {
    Drag("");
    EXPECT_NE(GetOutput().find("mouse 5,1 window 20,60 then 0,0 pointer"), std::string::npos) << GetOutput();
}

/* a handler that moves a window during the drag ends it and does not hang */
TEST_F(DragTapTest, HandlerMovesAWindow) {
    Drag("moves");
    EXPECT_NE(GetOutput().find("window 20,60 then 20,60 pointer"), std::string::npos) << GetOutput();
    EXPECT_NE(GetOutput().find("other window moved by 7"), std::string::npos) << GetOutput();
}

/* a task with a layer locked ends the requester that input.device is about to open */
TEST_F(DragTapTest, LockHolderEndsRequester) {
    Run("DmLayer", "", "PASS: the end");
}

INSTANTIATE_TEST_SUITE_P(Seeds, DragTest, ::testing::Range(1, 9));

/* A window or gadget goes away while another task is at work with it: one case
 * after the other, where ScreenStress has them in random order. */
class CloseBusyTest : public LxaUITest, public ::testing::WithParamInterface<const char *> {};

TEST_P(CloseBusyTest, Case) {
    int result = RunProgram("SYS:Tests/Intuition/CloseBusy", GetParam(), 60000);
    std::string output = GetOutput();

    EXPECT_EQ(result, 0) << output;
    EXPECT_NE(output.find("PASS: the end"), std::string::npos) << output;
    EXPECT_EQ(output.find("FAIL:"), std::string::npos) << output;
}

INSTANTIATE_TEST_SUITE_P(Cases, CloseBusyTest,
    ::testing::Values("string", "inactive", "working", "remove", "input", "lend", "held", "activate", "arrange",
                      "title", "depth", "requester", "console", "methods", "methods_close",
                      "dead", "dead_reused", "dead_string", "clip", "clip_lend", "clip_girport", "screen_font"),
    [](const ::testing::TestParamInfo<const char *> &info) { return std::string(info.param); });

TEST_F(IntuitionTest, BOOPSI) { RunIntuitionTest("BOOPSI"); }
TEST_F(IntuitionTest, BOOPSI_IC) { RunIntuitionTest("BOOPSI_IC"); }
TEST_F(IntuitionTest, DisplayAlert) { RunIntuitionTest("DisplayAlert"); }
TEST_F(IntuitionTest, DrawingHelpers) { RunIntuitionTest("DrawingHelpers"); }
TEST_F(IntuitionTest, GadgetClick) { RunIntuitionTest("GadgetClick"); }
TEST_F(IntuitionTest, GadgetRefresh) { RunIntuitionTest("GadgetRefresh"); }
TEST_F(IntuitionTest, GadgetClass) { RunIntuitionTest("GadgetClass"); }
TEST_F(IntuitionTest, GfxBaseFields) { RunIntuitionTest("GfxBaseFields"); }
TEST_F(IntuitionTest, IDCMP) { RunIntuitionTest("IDCMP"); }
TEST_F(IntuitionTest, IDCMPDeltaMove) { RunIntuitionTest("IDCMPDeltaMove"); }
TEST_F(IntuitionTest, IDCMPInput) { RunIntuitionTest("IDCMPInput"); }
TEST_F(IntuitionTest, IDCMPMenuVerify) { RunIntuitionTest("IDCMPMenuVerify"); }
TEST_F(IntuitionTest, IDCMPReqSet) { RunIntuitionTest("IDCMPReqSet"); }
TEST_F(IntuitionTest, IDCMPSizeVerify) { RunIntuitionTest("IDCMPSizeVerify"); }
TEST_F(IntuitionTest, InvalidArgs) { RunIntuitionTest("InvalidArgs"); }
TEST_F(IntuitionTest, MenuSelect) { RunIntuitionTest("MenuSelect"); }
TEST_F(IntuitionTest, MenuStrip) { RunIntuitionTest("MenuStrip"); }
TEST_F(IntuitionTest, PointerInput) { RunIntuitionTest("PointerInput"); }
TEST_F(IntuitionTest, RequesterBasic) { GTEST_SKIP() << "RequesterBasic has dedicated interactive coverage"; }
TEST_F(IntuitionTest, ScreenBasic) { RunIntuitionTest("ScreenBasic"); }
TEST_F(IntuitionTest, ScreenManipulation) { RunIntuitionTest("ScreenManipulation"); }
TEST_F(IntuitionTest, Validation) { RunIntuitionTest("Validation"); }
TEST_F(IntuitionTest, WindowBasic) { RunIntuitionTest("WindowBasic"); }
TEST_F(IntuitionTest, WindowManipulation) { RunIntuitionTest("WindowManipulation"); }

TEST_F(RequesterBasicDriverTest, SystemRequesterCancelAndConfirm) {
    /* Test 4 sync point: wait for READY: requester1_negative. SysReqHandler is
     * blocking on Wait() for a GADGETUP on the negative ("Cancel") gadget.
     *
     * Note: BuildSysRequest windows do NOT have WFLG_CLOSEGADGET, so we must
     * click the negative gadget rather than a close gadget. The requester has
     * exactly two gadgets: FirstGadget (positive/"Retry", index 0) and
     * FirstGadget->NextGadget (negative/"Cancel", index 1). */
    std::string output;
    bool saw_ready1 = false;
    for (int i = 0; i < 200; i++) {
        RunCyclesWithVBlank(5, 50000);
        output = GetOutput();
        if (output.find("READY: requester1_negative") != std::string::npos) {
            saw_ready1 = true;
            break;
        }
    }
    ASSERT_TRUE(saw_ready1) << output;

    ASSERT_TRUE(WaitForWindows(2, 5000));

    /* Click the negative gadget (index 1) in the requester (window index 1). */
    ASSERT_TRUE(ClickGadget(1, 1)) << "Failed to click negative gadget in requester 1";

    bool saw_cancel = false;
    for (int i = 0; i < 100; i++) {
        RunCyclesWithVBlank(10, 50000);
        output = GetOutput();
        if (output.find("OK: SysReqHandler returns the negative gadget's ID") != std::string::npos) {
            saw_cancel = true;
            break;
        }
    }
    EXPECT_TRUE(saw_cancel) << output;

    /* Test 5 sync point: wait for READY: requester2_positive. */
    bool saw_ready2 = false;
    for (int i = 0; i < 200; i++) {
        RunCyclesWithVBlank(5, 50000);
        output = GetOutput();
        if (output.find("READY: requester2_positive") != std::string::npos) {
            saw_ready2 = true;
            break;
        }
    }
    ASSERT_TRUE(saw_ready2) << output;

    ASSERT_TRUE(WaitForWindows(2, 5000));

    /* Click the positive gadget (index 0) in the requester (window index 1). */
    ASSERT_TRUE(ClickGadget(0, 1)) << "Failed to click positive gadget in requester 2";

    EXPECT_TRUE(lxa_wait_exit(10000));

    output = GetOutput();
    EXPECT_NE(output.find("OK: SysReqHandler returns the gadget ID"), std::string::npos)
        << output;
    EXPECT_NE(output.find("OK: FreeSysRequest closed the system requester"), std::string::npos)
        << output;
    EXPECT_NE(output.find("PASS: requester_basic all tests completed"), std::string::npos)
        << output;
}

TEST_F(DrawingHelpersDriverTest, RendersAndErasesContent) {
    std::string output;
    bool saw_before_erase = false;

    for (int i = 0; i < 40; i++) {
        RunCyclesWithVBlank(2, 50000);
        output = GetOutput();
        if (output.find("READY: before erase") != std::string::npos) {
            saw_before_erase = true;
            break;
        }
    }

    ASSERT_TRUE(saw_before_erase) << output;

    lxa_flush_display();

    EXPECT_EQ(CountContentPixels(
                  window_info.x + 12,
                  window_info.y + 6,
                  window_info.x + 42,
                  window_info.y + 15,
                  0),
              9 + 31 + 7)
        << "Expected DrawBorder output to be visible: two lines of the light border, one more of the dark one";

    EXPECT_GT(CountContentPixels(
                  window_info.x + 10,
                  window_info.y + 30,
                  window_info.x + 57,
                  window_info.y + 37,
                  3),
              10)
        << "Expected PrintIText output to be visible on its ground";

    EXPECT_GT(CountContentPixels(
                  window_info.x + 60,
                  window_info.y + 20,
                  window_info.x + 75,
                  window_info.y + 27,
                  0),
              18)
        << "Expected DrawImage chain output to be visible before EraseImage";

    /* AmigaOS 3.1 reference: DrawImageState() ignores the state for
     * standard images (drawn like DrawImage()) */
    EXPECT_EQ(ReadPixel(window_info.x + 90, window_info.y + 20), 1)
        << "Expected the standard image's set pixel";
    EXPECT_EQ(ReadPixel(window_info.x + 91, window_info.y + 21), 0)
        << "Expected the standard image's clear pixel";

    /* The sample waits Delay(50) (1 s of emulated time) before erasing;
     * allow up to 2 s (100 frames) on the deterministic clock. */
    bool saw_after_erase = false;
    for (int i = 0; i < 100; i++) {
        lxa_run_frames(1);
        output = GetOutput();
        if (output.find("READY: after erase") != std::string::npos) {
            saw_after_erase = true;
            break;
        }
    }

    ASSERT_TRUE(saw_after_erase) << output;

    lxa_flush_display();

    EXPECT_EQ(CountContentPixels(
                  window_info.x + 60,
                  window_info.y + 20,
                  window_info.x + 67,
                  window_info.y + 27,
                  0),
              0)
        << "Expected EraseImage to clear the image area";

    EXPECT_EQ(CountContentPixels(
                  window_info.x + 72,
                  window_info.y + 22,
                  window_info.x + 75,
                  window_info.y + 25,
                  0),
              0)
        << "Expected EraseImage to clear the chained image too (AmigaOS 3.1 reference)";

    EXPECT_TRUE(lxa_wait_exit(10000));

    output = GetOutput();
    EXPECT_NE(output.find("PASS: drawing_helpers all tests completed"), std::string::npos)
        << output;
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
