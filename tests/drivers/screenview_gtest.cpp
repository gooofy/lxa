/**
 * screenview_gtest.cpp - the Amiga screen in one host window (lxa --screen)
 *
 * Runs with SDL's dummy video driver: no window on the desktop, but real SDL
 * windows, sizes and pixels.  Tests/Intuition/ScreenFront has a window on the
 * Workbench screen (640x256 hires) and one on a red 320x256 lores screen and
 * prints the keys and buttons they get.
 */

#include "lxa_test.h"

#include <SDL.h>
#include <set>
#include <vector>

extern "C" {
#include "display.h"
}

using namespace lxa::testing;

namespace {

std::vector<SDL_Window *> HostWindows()
{
    std::vector<SDL_Window *> found;

    for (Uint32 id = 1; id < 200; id++)
        if (SDL_Window *w = SDL_GetWindowFromID(id))
            found.push_back(w);
    return found;
}

void Push(SDL_Event &e)
{
    ASSERT_EQ(SDL_PushEvent(&e), 1);
}

struct Colour { int r, g, b; };

bool operator==(const Colour &a, const Colour &b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
std::ostream &operator<<(std::ostream &o, const Colour &c) { return o << c.r << "," << c.g << "," << c.b; }

constexpr Colour kBlack{0, 0, 0}, kRed{255, 0, 0}, kRed565{248, 0, 0}, kGrey{170, 170, 170};

} // namespace

class ScreenViewTest : public LxaTest {
protected:
    bool rootless_ = false;
    Uint32 window_id_ = 0;      /* of the host window that is clicked in */

    void SetUp() override
    {
        setenv("SDL_VIDEODRIVER", "dummy", 1);
        setenv("SDL_AUDIODRIVER", "dummy", 1);
        setenv("DBUS_SESSION_BUS_ADDRESS", "disabled:", 1);     /* SDL asks for it with every driver */
        config.headless = false;
        config.rootless = rootless_;
        LxaTest::SetUp();
        ASSERT_TRUE(display_available());
        SDL_SetModState(KMOD_NONE);
    }

    void Start(const char *args = "")
    {
        ASSERT_EQ(lxa_load_program("SYS:Tests/Intuition/ScreenFront", args), 0);
        ASSERT_TRUE(WaitFor("READY")) << GetOutput();
        RunFrames(20);
        ASSERT_EQ(HostWindows().size(), 1u);
    }

    SDL_Window *Window() { return HostWindows().at(0); }

    bool WaitFor(const std::string &text)
    {
        for (EmuDeadline d(20000); GetOutput().find(text) == std::string::npos; RunFrames(1))
            if (d.Expired())
                return false;
        return true;
    }

    /* what the program prints on a key */
    void Key(SDL_Scancode sc, const std::string &expect)
    {
        SDL_Event e;

        ClearOutput();
        SDL_zero(e);
        e.key.keysym.scancode = sc;
        e.type = SDL_KEYDOWN;
        Push(e);
        e.type = SDL_KEYUP;
        Push(e);
        EXPECT_TRUE(WaitFor("key ")) << "no key arrived";
        RunFrames(10);
        EXPECT_EQ(GetOutput(), expect + "\n");
    }

    void ClickHost(int x, int y, const std::string &expect)
    {
        SDL_Event e;

        ClearOutput();
        SDL_zero(e);
        e.type = SDL_MOUSEBUTTONDOWN;
        e.button.button = SDL_BUTTON_LEFT;
        e.button.windowID = window_id_;
        e.button.x = x;
        e.button.y = y;
        Push(e);
        e.type = SDL_MOUSEBUTTONUP;
        Push(e);
        RunFrames(10);
        EXPECT_EQ(GetOutput().substr(0, GetOutput().find('\n')), expect) << "host position " << x << "," << y;
    }

    void ExpectSize(int w, int h)
    {
        int ww, wh;

        SDL_GetWindowSize(Window(), &ww, &wh);
        EXPECT_EQ(ww, w);
        EXPECT_EQ(wh, h);
    }

    /* the picture of `w` x `h` at the largest whole multiple the desktop has room for */
    void ExpectStartSize(int w, int h)
    {
        SDL_Rect r;
        int n = 1;

        ASSERT_EQ(SDL_GetDisplayUsableBounds(0, &r), 0);
        while (w * (n + 1) + 16 <= r.w && h * (n + 1) + 48 <= r.h)
            n++;
        ExpectSize(w * n, h * n);
    }

    void Resize(int w, int h)
    {
        SDL_SetWindowSize(Window(), w, h);
        RunFrames(3);
        ExpectSize(w, h);
    }

    /* `h` lines of the picture, from the top */
    std::vector<Uint32> Lines(int h)
    {
        int w, all;

        SDL_GetWindowSize(Window(), &w, &all);
        std::vector<Uint32> p(static_cast<size_t>(w) * h);
        SDL_Rect r = {0, 0, w, h};
        EXPECT_EQ(SDL_RenderReadPixels(SDL_GetRenderer(Window()), &r, SDL_PIXELFORMAT_ARGB8888, p.data(), w * 4), 0);
        return p;
    }

    std::set<Uint32> Colours()
    {
        std::vector<Uint32> p = Lines(20);
        return {p.begin(), p.end()};
    }

    /* how much black there is in the title bar, at factor 1 */
    double Ink(double factor)
    {
        double sum = 0;
        for (Uint32 p : Lines(static_cast<int>(20 * factor)))
            sum += 255 - (p >> 8 & 255);
        return sum / factor / factor;
    }

    Colour At(int x, int y) { return AtIn(Window(), x, y); }

    Colour AtIn(SDL_Window *w, int x, int y)
    {
        Uint32 p = 0;
        SDL_Rect r = {x, y, 1, 1};

        EXPECT_EQ(SDL_RenderReadPixels(SDL_GetRenderer(w), &r, SDL_PIXELFORMAT_ARGB8888, &p, 4), 0) << SDL_GetError();
        return {static_cast<int>(p >> 16 & 255), static_cast<int>(p >> 8 & 255), static_cast<int>(p & 255)};
    }
};

TEST_F(ScreenViewTest, HiresPalIsTwiceAsHighPerPixel)
{
    Start();
    ExpectStartSize(640, 512);
}

/* no click before: the active window hears the keyboard from the start, also
 * after the window that was active is gone */
TEST_F(ScreenViewTest, KeysNeedNoClick)
{
    Start();
    Key(SDL_SCANCODE_X, "wb key x");
    Key(SDL_SCANCODE_O, "wb key o");
    Key(SDL_SCANCODE_X, "lores key x");
    Key(SDL_SCANCODE_C, "lores key c");
    Key(SDL_SCANCODE_X, "wb key x");
}

TEST_F(ScreenViewTest, PointerInEveryWindowSize)
{
    Start();
    Resize(640, 512);
    ClickHost(0, 0, "wb button 68 0,0");
    ClickHost(639, 511, "wb button 68 639,255");
    ClickHost(101, 200, "wb button 68 101,100");
    ClickHost(101, 201, "wb button 68 101,100");
    Resize(1280, 1024);
    ClickHost(1279, 1023, "wb button 68 639,255");
    ClickHost(201, 399, "wb button 68 100,99");
    /* borders left and right, then above and below */
    Resize(1000, 512);
    ClickHost(180, 0, "wb button 68 0,0");
    ClickHost(819, 511, "wb button 68 639,255");
    ClickHost(10, 20, "wb button 68 0,10");
    ClickHost(999, 60, "wb button 68 639,30");      /* below the depth gadget */
    Resize(640, 900);
    ClickHost(5, 194, "wb button 68 5,0");
    ClickHost(5, 10, "wb button 68 5,0");
    ClickHost(5, 899, "wb button 68 5,255");
    /* half as large: every other pixel */
    Resize(320, 256);
    ClickHost(50, 60, "wb button 68 101,60");
}

/* the front screen is shown, in its own proportions, and gets the pointer */
TEST_F(ScreenViewTest, ScreensChangePlaces)
{
    Start();
    Resize(640, 512);
    Colour wb = At(320, 250);
    EXPECT_FALSE(wb == kRed);

    Key(SDL_SCANCODE_O, "wb key o");
    EXPECT_EQ(HostWindows().size(), 1u);
    ExpectSize(640, 512);           /* 320x256 lores is as large as 640x256 hires */
    EXPECT_EQ(At(320, 250), kRed);
    EXPECT_EQ(At(639, 511), kRed);
    ClickHost(639, 511, "lores button 68 319,255");
    ClickHost(101, 201, "lores button 68 50,100");

    Key(SDL_SCANCODE_T, "lores key t");
    EXPECT_EQ(At(320, 250), wb);
    ClickHost(101, 201, "wb button 68 101,100");

    Key(SDL_SCANCODE_F, "wb key f");
    EXPECT_EQ(At(320, 250), kRed);
    Key(SDL_SCANCODE_C, "lores key c");
    EXPECT_EQ(At(320, 250), wb);
    EXPECT_EQ(HostWindows().size(), 1u);
}

/* a program's own bitmap that is lower than the screen: nothing of the memory behind it */
TEST_F(ScreenViewTest, SmallBitmapEndsWhereItEnds)
{
    Start("small");
    Resize(640, 512);
    Key(SDL_SCANCODE_O, "wb key o");
    EXPECT_EQ(At(320, 20), kRed);
    EXPECT_EQ(At(320, 126), kRed);
    for (int y = 130; y < 512; y += 38)
        EXPECT_EQ(At(320, y), kGrey) << y;      /* pen 0; the ones there would be pen 3 */
    Key(SDL_SCANCODE_C, "lores key c");
}

TEST_F(ScreenViewTest, ScreenOpenedBehindStaysThere)
{
    Start();
    Resize(640, 512);
    Colour wb = At(320, 250);
    Key(SDL_SCANCODE_B, "wb key b");
    EXPECT_EQ(At(320, 250), wb);
    ClickHost(101, 201, "wb button 68 101,100");
    Key(SDL_SCANCODE_F, "wb key f");
    EXPECT_EQ(At(320, 250), kRed);
}

/* the screen is shown from its first line, wherever it was dragged to */
TEST_F(ScreenViewTest, PointerOnADraggedScreen)
{
    Start();
    Resize(640, 512);
    Key(SDL_SCANCODE_O, "wb key o");
    Key(SDL_SCANCODE_D, "lores key d");
    ClickHost(101, 0, "lores button 68 50,0");
    ClickHost(101, 201, "lores button 68 50,100");
    ClickHost(101, 511, "lores button 68 50,255");
}

TEST_F(ScreenViewTest, BordersAreBlackAndPixelsSharp)
{
    Start();
    Key(SDL_SCANCODE_O, "wb key o");
    Resize(1000, 512);
    EXPECT_EQ(At(179, 250), kBlack);
    EXPECT_EQ(At(180, 250), kRed);
    EXPECT_EQ(At(819, 250), kRed);
    EXPECT_EQ(At(820, 250), kBlack);
    Resize(700, 900);               /* 700x560 */
    EXPECT_EQ(At(350, 169), kBlack);
    EXPECT_EQ(At(350, 170), kRed);
    EXPECT_EQ(At(699, 729), kRed);
    EXPECT_EQ(At(350, 730), kBlack);
}

/* the title bar's text: a stroke is as wide everywhere, whatever the size; whole
 * multiples have the screen's colours only */
TEST_F(ScreenViewTest, EvenStrokesAtOddSizes)
{
    Start("bar");
    Resize(640, 512);
    std::set<Uint32> colours = Colours();
    double ink = Ink(1.0);

    ASSERT_GT(ink, 0);
    for (int n = 2; n <= 3; n++)
    {
        Resize(640 * n, 512 * n);
        EXPECT_EQ(Colours(), colours);
        EXPECT_NEAR(Ink(n), ink, ink * 0.001);
    }
    for (double f : {616 / 640.0, 1.4, 1.5, 1248 / 640.0})
    {
        Resize(static_cast<int>(640 * f), static_cast<int>(512 * f));
        EXPECT_GT(Colours().size(), colours.size()) << f;
        EXPECT_NEAR(Ink(f), ink, ink * 0.05) << f;
    }
}

/* what the renderer kept is gone (a display driver restarted): drawn again */
TEST_F(ScreenViewTest, PictureSurvivesLostTargets)
{
    Start();
    Key(SDL_SCANCODE_O, "wb key o");
    Resize(900, 720);
    for (Uint32 type : {SDL_RENDER_TARGETS_RESET, SDL_RENDER_DEVICE_RESET})
    {
        SDL_Event e;
        SDL_Renderer *r = SDL_GetRenderer(Window());

        SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
        SDL_RenderClear(r);
        EXPECT_EQ(At(450, 360), kBlack);
        SDL_zero(e);
        e.type = type;
        Push(e);
        RunFrames(3);
        EXPECT_EQ(At(450, 360), kRed);
    }
}

TEST_F(ScreenViewTest, ClosingTheWindowQuits)
{
    SDL_Event e;

    Start();
    SDL_zero(e);
    e.type = SDL_WINDOWEVENT;
    e.window.event = SDL_WINDOWEVENT_CLOSE;
    e.window.windowID = SDL_GetWindowID(Window());
    Push(e);
    lxa_run_frames(2);
    EXPECT_FALSE(lxa_is_running());
}

class ScreenViewRtgTest : public ScreenViewTest {
protected:
    ScreenViewRtgTest() { config.rtg = true; }
};

/* square pixels on the graphics board, then back to the Workbench screen */
TEST_F(ScreenViewRtgTest, RtgScreensAreOneToOne)
{
    ASSERT_EQ(lxa_load_program("SYS:Tests/Graphics/RtgScreen", "50031100"), 0);
    ASSERT_TRUE(WaitFor("READY")) << GetOutput();
    RunFrames(10);
    ASSERT_EQ(HostWindows().size(), 1u);
    ExpectStartSize(640, 480);
    Resize(640, 480);
    EXPECT_EQ(At(9, 9), kBlack);
    EXPECT_EQ(At(10, 10), kRed565);
    EXPECT_EQ(At(109, 109), kRed565);
    EXPECT_EQ(At(110, 109), kBlack);
}

/* a host window for each window on the Workbench screen and for each other
 * screen: its positions are on that screen, wherever that is */
class RootlessScreenTest : public ScreenViewTest {
protected:
    void SetUp() override
    {
        rootless_ = true;
        ScreenViewTest::SetUp();
    }

    static SDL_Window *Titled(const std::string &title)
    {
        for (SDL_Window *w : HostWindows())
            if (title == SDL_GetWindowTitle(w))
                return w;
        return nullptr;
    }

    void ClickIn(SDL_Window *w, int x, int y, const std::string &expect)
    {
        ASSERT_NE(w, nullptr);
        window_id_ = SDL_GetWindowID(w);
        ClickHost(x, y, expect);
    }
};

TEST_F(RootlessScreenTest, PointerOnADraggedScreen)
{
    Start();
    SDL_Window *wb = Window();
    Key(SDL_SCANCODE_O, "wb key o");
    SDL_Window *lores = Titled("Lores");
    ClickIn(lores, 100, 101, "lores button 68 100,101");
    ClickIn(wb, 100, 101, "wb button 68 100,101");     /* its own window, though the other screen is in front */
    ClickIn(lores, 100, 101, "lores button 68 100,101");
    Key(SDL_SCANCODE_D, "lores key d");
    ClickIn(lores, 100, 101, "lores button 68 100,101");
    ClickIn(lores, 100, 10, "lores button 68 100,10");
    ClickIn(lores, 100, 255, "lores button 68 100,255");
    ClickIn(wb, 100, 101, "wb button 68 100,101");
    ClickIn(wb, 600, 5, "wb button 68 600,5");
}

/* the same for windows with a host window of their own: the Workbench screen moves */
TEST_F(RootlessScreenTest, PointerInAWindowOnADraggedWorkbench)
{
    Start();
    Key(SDL_SCANCODE_D, "wb key d");
    ClickIn(Window(), 100, 101, "wb button 68 100,101");
    ClickIn(Window(), 100, 5, "wb button 68 100,5");
}

/* every host window shows its own window's contents, whatever is in front of it */
TEST_F(RootlessScreenTest, OwnContentsInEveryDepth)
{
    /* pen of window One after each step; Two and Three keep theirs */
    static const struct { const char *what; int pen; } steps[] = {
        {"WindowToFront", 1}, {"drawn in front", 0}, {"WindowToBack", 0}, {"MoveWindowInFrontOf", 0}};
    /* One's parts below Two and Three; Two's below One and Three; Three's below both */
    static const int in[3][4][2] = {{{30, 40}, {100, 60}, {160, 80}, {180, 85}},
                                    {{20, 30}, {100, 60}, {150, 80}, {180, 40}},
                                    {{20, 25}, {60, 30}, {100, 60}, {180, 80}}};
    static const char *titles[] = {"One", "Two", "Three"};
    Colour pens[4];

    ASSERT_EQ(lxa_load_program("SYS:Tests/Intuition/DepthOrder", ""), 0);
    ASSERT_TRUE(WaitFor("READY")) << GetOutput();
    RunFrames(20);
    ASSERT_EQ(HostWindows().size(), 3u);

    /* a host window begins at the screen's first line (rootless_layout.h) */
    auto at = [&](int w, int i) { return AtIn(Titled(titles[w]), in[w][i][0], 20 + 30 * w + in[w][i][1]); };
    for (int w = 0; w < 3; w++)
        pens[w + 1] = at(w, w == 2 ? 3 : 0);
    pens[0] = AtIn(Titled("One"), 7, 80);       /* outside of what it fills */
    EXPECT_FALSE(pens[1] == pens[2] || pens[1] == pens[3] || pens[2] == pens[3] || pens[0] == pens[1]);

    for (int step = 0; step <= 4; step++)
    {
        const char *what = step ? steps[step - 1].what : "opened";

        if (step)
            Key(SDL_SCANCODE_X, "key " + std::to_string(step));
        for (int w = 0; w < 3; w++)
            for (int i = 0; i < 4; i++)
                EXPECT_EQ(at(w, i), pens[w || !step ? w + 1 : steps[step - 1].pen])
                    << what << ": " << titles[w] << " at " << in[w][i][0] << "," << in[w][i][1];
    }
}

int main(int argc, char **argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
