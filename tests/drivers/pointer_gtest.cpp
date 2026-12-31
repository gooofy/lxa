/**
 * pointer_gtest.cpp - the mouse pointer that lxa shows (lxa_get_pointer()).
 *
 * What AmigaOS 3.1 does is in the probes intuition/pointer* and rtg/pointer.  Here: what
 * the host makes of it, and pointers that are wrong or gone.
 */

#include "lxa_test.h"

#include <memory>

using namespace lxa::testing;

class PointerTest : public LxaTest {
protected:
    std::unique_ptr<lxa_pointer_t> pointer_ = std::make_unique<lxa_pointer_t>();

    /* the steps of tests/cli/pointertool.c, up to the first one */
    void Start(const std::string& steps) {
        ASSERT_EQ(lxa_load_program("SYS:Tests/Cli/pointertool", steps.c_str()), 0);
        Step("ready");
    }

    /* the program has done this step, and a few frames are over */
    void Step(const std::string& name) {
        size_t at = std::string::npos;

        for (int i = 0; i < 500 && at == std::string::npos; i++) {
            lxa_run_frames(1);
            at = GetOutput().find(name + "\n", seen_);
        }
        ASSERT_NE(at, std::string::npos) << name << " after: " << GetOutput();
        seen_ = at + name.size() + 1;
        lxa_run_frames(3);
        ASSERT_TRUE(lxa_get_pointer(pointer_.get()));
    }

    int Pen(int x, int y) const { return pointer_->pixels[y * pointer_->width + x]; }

    int Seen() const {
        int n = 0;
        for (int i = 0; i < pointer_->width * pointer_->height; i++)
            n += pointer_->pixels[i] != 0;
        return n;
    }

    /* all pixels have this pen */
    void ExpectPen(int pen) const {
        ASSERT_EQ(pointer_->height, 16);
        for (int i = 0; i < 16 * 16; i++)
            ASSERT_EQ(pointer_->pixels[i], pen) << i;
    }

    void ExpectDefault() const {
        EXPECT_EQ(pointer_->kind, LXA_POINTER_DEFAULT);
        EXPECT_EQ(pointer_->width, 16);
        EXPECT_EQ(pointer_->height, 16);
        EXPECT_GT(Seen(), 0);
    }

    size_t seen_ = 0;
};

TEST_F(PointerTest, NothingWithoutAScreen) {
    memset(pointer_.get(), 0xff, sizeof(*pointer_));
    EXPECT_FALSE(lxa_get_pointer(pointer_.get()));
    EXPECT_EQ(pointer_->height, 0);
    EXPECT_FALSE(lxa_get_pointer(nullptr));
}

TEST_F(PointerTest, Kinds) {
    Start("own data hide object busy default");
    ExpectDefault();
    EXPECT_NE(pointer_->window, 0u);
    /* the pointer's own pixels are twice as wide as the hires screen's */
    EXPECT_EQ(pointer_->pixel_width, 2);
    EXPECT_EQ(pointer_->pixel_height, 1);
    EXPECT_EQ(pointer_->colors[1], 0xee4444u);
    EXPECT_EQ(pointer_->colors[2], 0x000000u);
    EXPECT_EQ(pointer_->colors[3], 0xeeeeccu);

    Step("own");
    EXPECT_EQ(pointer_->kind, LXA_POINTER_WINDOW);
    EXPECT_EQ(pointer_->left, -16);
    EXPECT_EQ(pointer_->top, -8);
    EXPECT_EQ(Pen(0, 0), 1);
    EXPECT_EQ(Pen(8, 8), 3);
    EXPECT_EQ(Seen(), 256);

    Step("data");           /* without a call */
    ExpectPen(2);

    Step("hide");
    EXPECT_EQ(pointer_->kind, LXA_POINTER_WINDOW);
    EXPECT_EQ(pointer_->height, 0);

    Step("object");
    EXPECT_EQ(pointer_->kind, LXA_POINTER_OBJECT);
    EXPECT_EQ(pointer_->width, 32);
    EXPECT_EQ(pointer_->height, 20);
    EXPECT_EQ(pointer_->pixel_width, 1);
    EXPECT_EQ(pointer_->left, -4);
    EXPECT_EQ(pointer_->top, -2);
    EXPECT_EQ(Pen(0, 0), 1);
    EXPECT_EQ(Pen(8, 0), 2);
    EXPECT_EQ(Pen(31, 19), 3);

    Step("busy");
    EXPECT_EQ(pointer_->kind, LXA_POINTER_BUSY);
    EXPECT_EQ(pointer_->height, 16);
    EXPECT_GT(Seen(), 0);

    Step("default");
    ExpectDefault();
}

TEST_F(PointerTest, WrongOnes) {
    Start("null odd tall wild registers default");
    Step("null");
    ExpectDefault();
    Step("odd");            /* the chips do not know odd addresses */
    EXPECT_EQ(pointer_->kind, LXA_POINTER_WINDOW);
    EXPECT_EQ(pointer_->height, 16);
    Step("tall");           /* 32000 = 125 * 256; no memory there */
    EXPECT_EQ(pointer_->kind, LXA_POINTER_WINDOW);
    EXPECT_EQ(pointer_->height, 0);
    Step("wild");           /* registers of the chips: they are not read */
    EXPECT_EQ(pointer_->height, 255);
    EXPECT_EQ(Seen(), 0);
    Step("registers");
    EXPECT_EQ(pointer_->kind, LXA_POINTER_OBJECT);
    EXPECT_EQ(pointer_->height, 0);
    Step("default");
    ExpectDefault();
}

/* the active window's; a closed window's image is not looked at any more */
TEST_F(PointerTest, Windows) {
    Start("own second first gone default second gone");
    Step("own");
    uint32_t first = pointer_->window;
    Step("second");
    EXPECT_NE(pointer_->window, first);
    ExpectPen(2);
    Step("first");
    EXPECT_EQ(pointer_->window, first);
    EXPECT_EQ(Pen(8, 8), 3);
    Step("gone");
    EXPECT_EQ(Pen(8, 8), 3);
    EXPECT_EQ(Pen(0, 0), 1);
    Step("default");
    ExpectDefault();
    Step("second");
    ExpectPen(2);
    Step("gone");           /* the active one: its image has pen 3 now */
    ExpectDefault();
}

/* the front screen's colors and pixels, the active window's pointer */
TEST_F(PointerTest, ScreensAndColors) {
    Start("own colors lores back close laced close super");
    Step("colors");
    EXPECT_EQ(pointer_->colors[1], 0xff0000u);
    EXPECT_EQ(pointer_->colors[2], 0x00ff00u);
    EXPECT_EQ(pointer_->colors[3], 0x0000ffu);
    Step("lores");
    EXPECT_EQ(pointer_->kind, LXA_POINTER_WINDOW);
    EXPECT_EQ(pointer_->pixel_width, 1);
    EXPECT_EQ(pointer_->left, -8);
    EXPECT_EQ(pointer_->colors[1], 0xee4444u);
    Step("back");
    EXPECT_EQ(pointer_->pixel_width, 2);
    EXPECT_EQ(pointer_->colors[1], 0xff0000u);
    Step("close");
    Step("laced");
    EXPECT_EQ(pointer_->pixel_width, 2);
    EXPECT_EQ(pointer_->pixel_height, 2);
    EXPECT_EQ(pointer_->top, -16);
    Step("close");
    Step("super");
    EXPECT_EQ(pointer_->pixel_width, 4);
    EXPECT_EQ(pointer_->pixel_height, 1);
    EXPECT_EQ(pointer_->left, -32);
}

class PointerOnTheBoardTest : public PointerTest {
protected:
    PointerOnTheBoardTest() { config.rtg = true; }
};

/* Picasso96 copies the image into the board when a pointer is set: what the program writes
 * into it afterwards is not seen.  The colors are the screen's, live. */
TEST_F(PointerOnTheBoardTest, TheCopyCounts) {
    Start("board own data colors own object default");
    Step("board");
    ExpectDefault();
    EXPECT_EQ(pointer_->pixel_width, 1);

    Step("own");
    EXPECT_EQ(pointer_->kind, LXA_POINTER_WINDOW);
    EXPECT_EQ(pointer_->pixel_width, 1);
    EXPECT_EQ(pointer_->pixel_height, 1);
    EXPECT_EQ(pointer_->left, -8);
    EXPECT_EQ(pointer_->top, -8);
    EXPECT_EQ(Pen(0, 0), 1);
    EXPECT_EQ(Pen(8, 8), 3);
    EXPECT_NE(pointer_->colors[1], 0xff0000u);

    Step("data");
    EXPECT_EQ(Pen(0, 0), 1);
    EXPECT_EQ(Pen(8, 8), 3);

    Step("colors");
    EXPECT_EQ(pointer_->colors[1], 0xff0000u);
    EXPECT_EQ(pointer_->colors[2], 0x00ff00u);
    EXPECT_EQ(pointer_->colors[3], 0x0000ffu);

    Step("own");                /* set again: a new copy */
    EXPECT_EQ(Pen(0, 0), 1);
    Step("object");             /* one pixel of the board each, though they are those of a hires screen */
    EXPECT_EQ(pointer_->kind, LXA_POINTER_OBJECT);
    EXPECT_EQ(pointer_->pixel_width, 1);
    EXPECT_EQ(pointer_->width, 32);
    EXPECT_EQ(pointer_->left, -4);
    EXPECT_EQ(pointer_->top, -2);
    Step("default");
    ExpectDefault();
}

/* in true color the pointer's colors belong to the copy, too */
TEST_F(PointerOnTheBoardTest, TrueColor) {
    Start("board16 own colors own");
    Step("board16");
    Step("own");
    const uint32_t before = pointer_->colors[1];
    EXPECT_NE(before, 0xff0000u);
    Step("colors");
    EXPECT_EQ(pointer_->colors[1], before);
    Step("own");
    EXPECT_EQ(pointer_->colors[1], 0xff0000u);
    EXPECT_EQ(pointer_->colors[3], 0x0000ffu);
}

/* a second machine in the same process starts afresh */
TEST_F(PointerTest, NothingIsLeft) {
    Start("own");
    Step("own");
    lxa_shutdown();
    EXPECT_FALSE(lxa_get_pointer(pointer_.get()));
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
