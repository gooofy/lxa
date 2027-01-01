/**
 * hostinput_gtest.cpp - keyboard and mouse as the host window delivers them
 *
 * Every other driver injects Amiga raw keys.  This one pushes SDL events
 * (SDL's dummy video driver, no window on the desktop) through
 * display_poll_events(), the code a person's keyboard and mouse go through.
 *
 * The expected qualifiers were read on AmigaOS 3.1 with keys and buttons
 * pressed at the emulated machine's own keyboard and mouse: a button counts
 * in every event while it is held, IEQUALIFIER_RELATIVEMOUSE stays set once
 * the mouse was used, repeats of a held key carry IEQUALIFIER_REPEAT,
 * qualifier keys do not repeat and Caps Lock sends one code for "on" and
 * one for "off".
 */

#include "lxa_test.h"

#include <SDL.h>
#include <algorithm>
#include <unistd.h>

extern "C" {
#include "config.h"
#include "display.h"
}

using namespace lxa::testing;

namespace {

constexpr int kRelative = 0x8000, kLeft = 0x4000, kRight = 0x2000, kMiddle = 0x1000;
constexpr int kRepeat = 0x0200, kKeypad = 0x0100;

/* sym is what the host's own layout makes of the key: it matters for Caps Lock only */
void PushKey(SDL_Scancode sc, bool down, int mod = KMOD_NONE, bool repeat = false, SDL_Keycode sym = SDLK_UNKNOWN)
{
    SDL_Event e;

    SDL_zero(e);
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    e.key.repeat = repeat;
    e.key.keysym.scancode = sc;
    e.key.keysym.sym = sym;
    e.key.keysym.mod = static_cast<Uint16>(mod);
    ASSERT_EQ(SDL_PushEvent(&e), 1);
}

void PushButton(int button, bool down, int x = 10, int y = 10)
{
    SDL_Event e;

    SDL_zero(e);
    e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    e.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    e.button.button = static_cast<Uint8>(button);
    e.button.clicks = 1;
    e.button.x = x;
    e.button.y = y;
    ASSERT_EQ(SDL_PushEvent(&e), 1);
}

void PushMotion(int x, int y)
{
    SDL_Event e;

    SDL_zero(e);
    e.type = SDL_MOUSEMOTION;
    e.motion.x = x;
    e.motion.y = y;
    ASSERT_EQ(SDL_PushEvent(&e), 1);
}

/* the pointer or the keyboard comes back to a host window */
void PushWindowEvent(Uint8 what)
{
    SDL_Event e;

    SDL_zero(e);
    e.type = SDL_WINDOWEVENT;
    e.window.event = what;
    ASSERT_EQ(SDL_PushEvent(&e), 1);
}

/* the close button of a host window that is not the last one */
void PushClose(Uint32 window)
{
    SDL_Event e;

    SDL_zero(e);
    e.type = SDL_WINDOWEVENT;
    e.window.event = SDL_WINDOWEVENT_CLOSE;
    e.window.windowID = window;
    ASSERT_EQ(SDL_PushEvent(&e), 1);
}

Uint32 HostWindow(const char *title)
{
    for (Uint32 id = 1; id < 1000; id++) {
        SDL_Window *w = SDL_GetWindowFromID(id);
        if (w && !strcmp(SDL_GetWindowTitle(w), title))
            return id;
    }
    return 0;
}

/* the events lxa queued, one per line: "key 20 0001", "button 68 c000", ... */
std::string Queued(bool *quit = nullptr)
{
    std::string out;
    display_event_t ev;
    bool q = display_poll_events();

    if (quit)
        *quit = q;
    while (display_get_event(&ev)) {
        char line[64];
        const char *kind = ev.type == DISPLAY_EVENT_KEY ? "key" : ev.type == DISPLAY_EVENT_MOUSEBUTTON ? "button" :
                           ev.type == DISPLAY_EVENT_MOUSEMOVE ? "move" : ev.type == DISPLAY_EVENT_CLOSEWINDOW ? "close" :
                           ev.type == DISPLAY_EVENT_QUIT ? "quit" : "other";
        snprintf(line, sizeof(line), "%s %02x %04x\n", kind,
                 ev.type == DISPLAY_EVENT_KEY ? ev.rawkey : ev.button_code, ev.qualifier);
        out += line;
    }
    return out;
}

std::string Line(const char *kind, int code, int qualifier)
{
    char line[64];

    snprintf(line, sizeof(line), "%s %02x %04x\n", kind, code, qualifier);
    return line;
}

} // namespace

class HostInputTest : public LxaTest {
protected:
    void SetUp() override
    {
        setenv("SDL_VIDEODRIVER", "dummy", 1);
        setenv("SDL_AUDIODRIVER", "dummy", 1);
        setenv("DBUS_SESSION_BUS_ADDRESS", "disabled:", 1);     /* SDL asks for it with every driver */
        config.headless = false;
        LxaTest::SetUp();
        ASSERT_TRUE(display_available());
        SDL_SetModState(KMOD_NONE);
        SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
        Queued();
    }

    /* a config.ini with this [keyboard] section; what lxa says about it */
    std::string Configure(const std::string &keyboard)
    {
        char path[] = "/tmp/lxa_test_config_XXXXXX";
        int fd = mkstemp(path);
        std::string ini = "[keyboard]\n" + keyboard;

        EXPECT_GE(fd, 0);
        EXPECT_EQ(write(fd, ini.data(), ini.size()), static_cast<ssize_t>(ini.size()));
        close(fd);
        ::testing::internal::CaptureStdout();       /* where liblxa says it, lxa: stderr (test_cli.py) */
        EXPECT_TRUE(config_load(path));
        unlink(path);
        return ::testing::internal::GetCapturedStdout();
    }

    /* what a press and a release of the key give */
    std::string Tap(SDL_Scancode sc)
    {
        PushKey(sc, true);
        PushKey(sc, false);
        return Queued();
    }

    void TypeKey(SDL_Scancode sc, bool shift)
    {
        int mod = shift ? KMOD_LSHIFT : KMOD_NONE;

        if (shift)
            PushKey(SDL_SCANCODE_LSHIFT, true, mod);
        PushKey(sc, true, mod);
        PushKey(sc, false, mod);
        if (shift)
            PushKey(SDL_SCANCODE_LSHIFT, false);
        RunFrames(2);
    }

    /* the keys a person presses on a US keyboard for the text */
    void Type(const std::string &text)
    {
        static const struct { const char *chars; SDL_Scancode sc; } keys[] = {
            {"`~", SDL_SCANCODE_GRAVE}, {"1!", SDL_SCANCODE_1}, {"2@", SDL_SCANCODE_2}, {"3#", SDL_SCANCODE_3},
            {"4$", SDL_SCANCODE_4}, {"5%", SDL_SCANCODE_5}, {"6^", SDL_SCANCODE_6}, {"7&", SDL_SCANCODE_7},
            {"8*", SDL_SCANCODE_8}, {"9(", SDL_SCANCODE_9}, {"0)", SDL_SCANCODE_0}, {"-_", SDL_SCANCODE_MINUS},
            {"=+", SDL_SCANCODE_EQUALS}, {"\\|", SDL_SCANCODE_BACKSLASH}, {"[{", SDL_SCANCODE_LEFTBRACKET},
            {"]}", SDL_SCANCODE_RIGHTBRACKET}, {";:", SDL_SCANCODE_SEMICOLON}, {"'\"", SDL_SCANCODE_APOSTROPHE},
            {",<", SDL_SCANCODE_COMMA}, {".>", SDL_SCANCODE_PERIOD}, {"/?", SDL_SCANCODE_SLASH},
            {" ", SDL_SCANCODE_SPACE}, {"\n", SDL_SCANCODE_RETURN},
        };

        for (char c : text) {
            bool found = false;

            if (isalpha(static_cast<unsigned char>(c))) {
                TypeKey(static_cast<SDL_Scancode>(SDL_SCANCODE_A + (tolower(c) - 'a')), isupper(c) != 0);
                continue;
            }
            for (const auto &k : keys)
                for (int shift = 0; shift < 2 && k.chars[shift]; shift++)
                    if (k.chars[shift] == c) {
                        TypeKey(k.sc, shift != 0);
                        found = true;
                    }
            ASSERT_TRUE(found) << "no key for '" << c << "'";
        }
    }

    bool WaitForOutput(const char *text)
    {
        EmuDeadline d(20000);

        while (GetOutput().find(text) == std::string::npos) {
            if (d.Expired())
                return false;
            RunFrames(1);
        }
        return true;
    }
};

/* every key of the Amiga keyboard that a PC keyboard has, by position */
TEST_F(HostInputTest, KeysByPosition)
{
    static const struct { SDL_Scancode sc; int rawkey; int qualifier; } keys[] = {
        {SDL_SCANCODE_GRAVE, 0x00, 0}, {SDL_SCANCODE_1, 0x01, 0}, {SDL_SCANCODE_2, 0x02, 0}, {SDL_SCANCODE_3, 0x03, 0},
        {SDL_SCANCODE_4, 0x04, 0}, {SDL_SCANCODE_5, 0x05, 0}, {SDL_SCANCODE_6, 0x06, 0}, {SDL_SCANCODE_7, 0x07, 0},
        {SDL_SCANCODE_8, 0x08, 0}, {SDL_SCANCODE_9, 0x09, 0}, {SDL_SCANCODE_0, 0x0A, 0}, {SDL_SCANCODE_MINUS, 0x0B, 0},
        {SDL_SCANCODE_EQUALS, 0x0C, 0}, {SDL_SCANCODE_BACKSLASH, 0x0D, 0},
        {SDL_SCANCODE_Q, 0x10, 0}, {SDL_SCANCODE_W, 0x11, 0}, {SDL_SCANCODE_E, 0x12, 0}, {SDL_SCANCODE_R, 0x13, 0},
        {SDL_SCANCODE_T, 0x14, 0}, {SDL_SCANCODE_Y, 0x15, 0}, {SDL_SCANCODE_U, 0x16, 0}, {SDL_SCANCODE_I, 0x17, 0},
        {SDL_SCANCODE_O, 0x18, 0}, {SDL_SCANCODE_P, 0x19, 0}, {SDL_SCANCODE_LEFTBRACKET, 0x1A, 0},
        {SDL_SCANCODE_RIGHTBRACKET, 0x1B, 0},
        {SDL_SCANCODE_A, 0x20, 0}, {SDL_SCANCODE_S, 0x21, 0}, {SDL_SCANCODE_D, 0x22, 0}, {SDL_SCANCODE_F, 0x23, 0},
        {SDL_SCANCODE_G, 0x24, 0}, {SDL_SCANCODE_H, 0x25, 0}, {SDL_SCANCODE_J, 0x26, 0}, {SDL_SCANCODE_K, 0x27, 0},
        {SDL_SCANCODE_L, 0x28, 0}, {SDL_SCANCODE_SEMICOLON, 0x29, 0}, {SDL_SCANCODE_APOSTROPHE, 0x2A, 0},
        {SDL_SCANCODE_NONUSHASH, 0x2B, 0}, {SDL_SCANCODE_NONUSBACKSLASH, 0x30, 0},
        {SDL_SCANCODE_Z, 0x31, 0}, {SDL_SCANCODE_X, 0x32, 0}, {SDL_SCANCODE_C, 0x33, 0}, {SDL_SCANCODE_V, 0x34, 0},
        {SDL_SCANCODE_B, 0x35, 0}, {SDL_SCANCODE_N, 0x36, 0}, {SDL_SCANCODE_M, 0x37, 0}, {SDL_SCANCODE_COMMA, 0x38, 0},
        {SDL_SCANCODE_PERIOD, 0x39, 0}, {SDL_SCANCODE_SLASH, 0x3A, 0},
        {SDL_SCANCODE_SPACE, 0x40, 0}, {SDL_SCANCODE_BACKSPACE, 0x41, 0}, {SDL_SCANCODE_TAB, 0x42, 0},
        {SDL_SCANCODE_RETURN, 0x44, 0}, {SDL_SCANCODE_ESCAPE, 0x45, 0}, {SDL_SCANCODE_DELETE, 0x46, 0},
        {SDL_SCANCODE_UP, 0x4C, 0}, {SDL_SCANCODE_DOWN, 0x4D, 0}, {SDL_SCANCODE_RIGHT, 0x4E, 0}, {SDL_SCANCODE_LEFT, 0x4F, 0},
        {SDL_SCANCODE_F1, 0x50, 0}, {SDL_SCANCODE_F2, 0x51, 0}, {SDL_SCANCODE_F3, 0x52, 0}, {SDL_SCANCODE_F4, 0x53, 0},
        {SDL_SCANCODE_F5, 0x54, 0}, {SDL_SCANCODE_F6, 0x55, 0}, {SDL_SCANCODE_F7, 0x56, 0}, {SDL_SCANCODE_F8, 0x57, 0},
        {SDL_SCANCODE_F9, 0x58, 0}, {SDL_SCANCODE_F10, 0x59, 0},
        {SDL_SCANCODE_HELP, 0x5F, 0}, {SDL_SCANCODE_INSERT, 0x5F, 0},   /* a PC has no Help key */
        {SDL_SCANCODE_KP_0, 0x0F, kKeypad}, {SDL_SCANCODE_KP_1, 0x1D, kKeypad}, {SDL_SCANCODE_KP_2, 0x1E, kKeypad},
        {SDL_SCANCODE_KP_3, 0x1F, kKeypad}, {SDL_SCANCODE_KP_4, 0x2D, kKeypad}, {SDL_SCANCODE_KP_5, 0x2E, kKeypad},
        {SDL_SCANCODE_KP_6, 0x2F, kKeypad}, {SDL_SCANCODE_KP_7, 0x3D, kKeypad}, {SDL_SCANCODE_KP_8, 0x3E, kKeypad},
        {SDL_SCANCODE_KP_9, 0x3F, kKeypad}, {SDL_SCANCODE_KP_PERIOD, 0x3C, kKeypad}, {SDL_SCANCODE_KP_ENTER, 0x43, kKeypad},
        {SDL_SCANCODE_KP_MINUS, 0x4A, kKeypad}, {SDL_SCANCODE_KP_PLUS, 0x5E, kKeypad},
        {SDL_SCANCODE_KP_DIVIDE, 0x5C, kKeypad}, {SDL_SCANCODE_KP_MULTIPLY, 0x5D, kKeypad},
        {SDL_SCANCODE_KP_LEFTPAREN, 0x5A, kKeypad}, {SDL_SCANCODE_KP_RIGHTPAREN, 0x5B, kKeypad},
    };

    for (const auto &k : keys) {
        PushKey(k.sc, true);
        PushKey(k.sc, false);
        EXPECT_EQ(Queued(), Line("key", k.rawkey, k.qualifier) + Line("key", k.rawkey | 0x80, k.qualifier))
            << SDL_GetScancodeName(k.sc);
    }
}

TEST_F(HostInputTest, QualifierKeys)
{
    static const struct { SDL_Scancode sc; int mod; int rawkey; int qualifier; } keys[] = {
        {SDL_SCANCODE_LSHIFT, KMOD_LSHIFT, 0x60, 0x0001}, {SDL_SCANCODE_RSHIFT, KMOD_RSHIFT, 0x61, 0x0002},
        {SDL_SCANCODE_LCTRL, KMOD_LCTRL, 0x63, 0x0008}, {SDL_SCANCODE_LALT, KMOD_LALT, 0x64, 0x0010},
        {SDL_SCANCODE_RALT, KMOD_RALT, 0x65, 0x0020}, {SDL_SCANCODE_RALT, KMOD_MODE, 0x65, 0x0020},
        {SDL_SCANCODE_LGUI, KMOD_LGUI, 0x66, 0x0040}, {SDL_SCANCODE_RGUI, KMOD_RGUI, 0x67, 0x0080},
        /* Right Amiga on keyboards without a right GUI key */
        {SDL_SCANCODE_RCTRL, KMOD_RCTRL, 0x67, 0x0080}, {SDL_SCANCODE_APPLICATION, KMOD_NONE, 0x67, 0x0080},
    };

    for (const auto &k : keys) {
        PushKey(k.sc, true, k.mod);
        PushKey(k.sc, true, k.mod, true);       /* qualifier keys do not repeat */
        PushKey(SDL_SCANCODE_S, true, k.mod);
        PushKey(SDL_SCANCODE_S, false, k.mod);
        PushKey(k.sc, false);
        EXPECT_EQ(Queued(), Line("key", k.rawkey, k.qualifier) + Line("key", 0x21, k.qualifier) +
                            Line("key", 0xA1, k.qualifier) + Line("key", k.rawkey | 0x80, 0))
            << SDL_GetScancodeName(k.sc);
    }
}

/* down when it goes on, up when it goes off.  With X11 the modifiers of the
 * press that ends it still say "on" (read from SDL under Xvfb with real key
 * events); other systems say "off" there. */
TEST_F(HostInputTest, CapsLock)
{
    for (int off : {KMOD_CAPS, KMOD_NONE}) {
        PushKey(SDL_SCANCODE_CAPSLOCK, true, KMOD_CAPS);
        PushKey(SDL_SCANCODE_CAPSLOCK, false, KMOD_CAPS);
        PushKey(SDL_SCANCODE_A, true, KMOD_CAPS);
        PushKey(SDL_SCANCODE_A, false, KMOD_CAPS);
        PushKey(SDL_SCANCODE_CAPSLOCK, true, off);
        PushKey(SDL_SCANCODE_A, true, off);         /* before the key is up */
        PushKey(SDL_SCANCODE_A, false, off);
        PushKey(SDL_SCANCODE_CAPSLOCK, false);
        PushKey(SDL_SCANCODE_A, true);
        EXPECT_EQ(Queued(), Line("key", 0x62, 4) + Line("key", 0x20, 4) + Line("key", 0xA0, 4) + Line("key", 0xE2, 0) +
                            Line("key", 0x20, 0) + Line("key", 0xA0, 0) + Line("key", 0x20, 0));
    }

    /* switched on, then off, while another program had the keyboard */
    PushKey(SDL_SCANCODE_A, true, KMOD_CAPS);
    PushKey(SDL_SCANCODE_A, false, KMOD_CAPS);
    PushKey(SDL_SCANCODE_A, true);
    EXPECT_EQ(Queued(), Line("key", 0x62, 4) + Line("key", 0x20, 4) + Line("key", 0xA0, 4) + Line("key", 0xE2, 0) +
                        Line("key", 0x20, 0));

    /* switched on there, and off here */
    PushKey(SDL_SCANCODE_CAPSLOCK, true, KMOD_CAPS);
    PushKey(SDL_SCANCODE_CAPSLOCK, false);
    PushKey(SDL_SCANCODE_A, true);
    EXPECT_EQ(Queued(), Line("key", 0x62, 4) + Line("key", 0xE2, 0) + Line("key", 0x20, 0));
}

/* two host keys that are the same Amiga key: down with the first, up with the last */
TEST_F(HostInputTest, TwoKeysForOne)
{
    PushKey(SDL_SCANCODE_RCTRL, true, KMOD_RCTRL);
    PushKey(SDL_SCANCODE_APPLICATION, true, KMOD_RCTRL);
    PushKey(SDL_SCANCODE_APPLICATION, false, KMOD_RCTRL);
    PushKey(SDL_SCANCODE_S, true, KMOD_RCTRL);
    PushKey(SDL_SCANCODE_RCTRL, false);
    EXPECT_EQ(Queued(), Line("key", 0x67, 0x80) + Line("key", 0x21, 0x80) + Line("key", 0xE7, 0));

    PushKey(SDL_SCANCODE_APPLICATION, true);
    PushKey(SDL_SCANCODE_RCTRL, true, KMOD_RCTRL);
    PushKey(SDL_SCANCODE_RCTRL, false);
    PushKey(SDL_SCANCODE_S, true);
    PushKey(SDL_SCANCODE_APPLICATION, false);
    EXPECT_EQ(Queued(), Line("key", 0x67, 0x80) + Line("key", 0x21, 0x80) + Line("key", 0xE7, 0));
}

/* the qualifiers are the keys held.  SDL's modifiers follow what the host's
 * layout makes of a key: with Right Alt as the compose key it sets none, and it
 * may name both sides for one key. */
TEST_F(HostInputTest, QualifiersAreTheKeysHeld)
{
    PushKey(SDL_SCANCODE_RALT, true);
    PushKey(SDL_SCANCODE_S, true);
    PushKey(SDL_SCANCODE_RALT, false);
    PushKey(SDL_SCANCODE_S, false);
    EXPECT_EQ(Queued(), Line("key", 0x65, 0x20) + Line("key", 0x21, 0x20) + Line("key", 0xE5, 0) + Line("key", 0xA1, 0));

    PushKey(SDL_SCANCODE_RCTRL, true, KMOD_CTRL | KMOD_GUI);
    PushKey(SDL_SCANCODE_S, true, KMOD_CTRL | KMOD_GUI);
    SDL_SetModState(KMOD_CTRL);
    PushButton(SDL_BUTTON_LEFT, true);
    PushMotion(12, 12);
    PushKey(SDL_SCANCODE_RCTRL, false, KMOD_CTRL);
    PushKey(SDL_SCANCODE_S, false, KMOD_CTRL);
    PushButton(SDL_BUTTON_LEFT, false);
    EXPECT_EQ(Queued(), Line("key", 0x67, 0x80) + Line("key", 0x21, 0x80) +
                        Line("button", 0x68, kRelative | kLeft | 0x80) + Line("move", 0, kRelative | kLeft | 0x80) +
                        Line("key", 0xE7, kRelative | kLeft) + Line("key", 0xA1, kRelative | kLeft) +
                        Line("button", 0xE8, kRelative));
}

/* what SDL makes of an AltGr that is X11's Mode_switch */
TEST_F(HostInputTest, ModeSwitchIsRightAlt)
{
    PushKey(SDL_SCANCODE_MODE, true, KMOD_MODE);
    PushKey(SDL_SCANCODE_S, true, KMOD_MODE);
    PushKey(SDL_SCANCODE_MODE, false);
    EXPECT_EQ(Queued(), Line("key", 0x65, 0x20) + Line("key", 0x21, 0x20) + Line("key", 0xE5, 0));
    EXPECT_EQ(Configure("right_amiga = ralt\n"), "");
    EXPECT_EQ(Tap(SDL_SCANCODE_MODE), Line("key", 0x67, 0x80) + Line("key", 0xE7, 0));
}

/* xkb's ctrl:nocaps: the key is Caps Lock by its position, Left Ctrl by its
 * symbol, and there is no lock */
TEST_F(HostInputTest, CapsLockThatIsCtrl)
{
    PushKey(SDL_SCANCODE_CAPSLOCK, true, KMOD_LCTRL, false, SDLK_LCTRL);
    PushKey(SDL_SCANCODE_CAPSLOCK, true, KMOD_LCTRL, true, SDLK_LCTRL);
    PushKey(SDL_SCANCODE_C, true, KMOD_LCTRL);
    PushKey(SDL_SCANCODE_C, false, KMOD_LCTRL);
    PushKey(SDL_SCANCODE_LCTRL, true, KMOD_LCTRL, false, SDLK_LCTRL);
    PushKey(SDL_SCANCODE_CAPSLOCK, false, KMOD_LCTRL, false, SDLK_LCTRL);
    PushKey(SDL_SCANCODE_C, true, KMOD_LCTRL);
    PushKey(SDL_SCANCODE_LCTRL, false, KMOD_NONE, false, SDLK_LCTRL);
    PushKey(SDL_SCANCODE_C, false);
    EXPECT_EQ(Queued(), Line("key", 0x63, 8) + Line("key", 0x33, 8) + Line("key", 0xB3, 8) + Line("key", 0x33, 8) +
                        Line("key", 0xE3, 0) + Line("key", 0xB3, 0));

    /* the lock may still be there, on another key: it is followed */
    PushKey(SDL_SCANCODE_A, true, KMOD_CAPS);
    PushKey(SDL_SCANCODE_CAPSLOCK, true, KMOD_CAPS, false, SDLK_LCTRL);
    PushKey(SDL_SCANCODE_CAPSLOCK, false, KMOD_CAPS, false, SDLK_LCTRL);
    EXPECT_EQ(Queued(), Line("key", 0x62, 4) + Line("key", 0x20, 4) + Line("key", 0x63, 0xC) + Line("key", 0xE3, 4));
}

/* config.ini [keyboard]: the key is that Amiga key and nothing else, and it
 * takes the place of the keys that were */
TEST_F(HostInputTest, ChosenAmigaKeys)
{
    EXPECT_EQ(Configure("right_amiga = RAlt\n"), "");
    PushKey(SDL_SCANCODE_RALT, true, KMOD_RALT);
    PushKey(SDL_SCANCODE_RALT, true, KMOD_RALT, true);
    PushKey(SDL_SCANCODE_S, true, KMOD_RALT);
    PushKey(SDL_SCANCODE_S, false, KMOD_RALT);
    PushKey(SDL_SCANCODE_RALT, false);
    EXPECT_EQ(Queued(), Line("key", 0x67, 0x80) + Line("key", 0x21, 0x80) + Line("key", 0xA1, 0x80) + Line("key", 0xE7, 0));
    for (SDL_Scancode sc : {SDL_SCANCODE_RCTRL, SDL_SCANCODE_APPLICATION, SDL_SCANCODE_RGUI})
        EXPECT_EQ(Tap(sc), "") << SDL_GetScancodeName(sc);
    EXPECT_EQ(Tap(SDL_SCANCODE_LGUI), Line("key", 0x66, 0x40) + Line("key", 0xE6, 0));
    EXPECT_EQ(Tap(SDL_SCANCODE_LALT), Line("key", 0x64, 0x10) + Line("key", 0xE4, 0));

    /* both, with several keys each: down with the first, up with the last */
    EXPECT_EQ(Configure("left_amiga = lalt , F11\nright_amiga=ralt,f12\n"), "");
    PushKey(SDL_SCANCODE_LALT, true, KMOD_LALT);
    PushKey(SDL_SCANCODE_F12, true, KMOD_LALT);
    PushKey(SDL_SCANCODE_RALT, true, KMOD_ALT);
    PushKey(SDL_SCANCODE_F12, false, KMOD_ALT);
    PushKey(SDL_SCANCODE_M, true, KMOD_ALT);
    PushKey(SDL_SCANCODE_RALT, false, KMOD_LALT);
    PushKey(SDL_SCANCODE_LALT, false);
    EXPECT_EQ(Queued(), Line("key", 0x66, 0x40) + Line("key", 0x67, 0xC0) + Line("key", 0x37, 0xC0) +
                        Line("key", 0xE7, 0x40) + Line("key", 0xE6, 0));
    EXPECT_EQ(Tap(SDL_SCANCODE_F11), Line("key", 0x66, 0x40) + Line("key", 0xE6, 0));
    EXPECT_EQ(Tap(SDL_SCANCODE_LGUI), "");

    /* a key the other one had by default, and one that means Ctrl otherwise */
    EXPECT_EQ(Configure("right_amiga = lsuper\nleft_amiga = lctrl\n"), "");
    EXPECT_EQ(Tap(SDL_SCANCODE_LGUI), Line("key", 0x67, 0x80) + Line("key", 0xE7, 0));
    EXPECT_EQ(Tap(SDL_SCANCODE_LCTRL), Line("key", 0x66, 0x40) + Line("key", 0xE6, 0));
}

TEST_F(HostInputTest, KeyNames)
{
    static const struct { const char *name; SDL_Scancode sc; } keys[] = {
        {"ralt", SDL_SCANCODE_RALT}, {"lalt", SDL_SCANCODE_LALT}, {"rctrl", SDL_SCANCODE_RCTRL},
        {"lctrl", SDL_SCANCODE_LCTRL}, {"lsuper", SDL_SCANCODE_LGUI}, {"rsuper", SDL_SCANCODE_RGUI},
        {"menu", SDL_SCANCODE_APPLICATION}, {"capslock", SDL_SCANCODE_CAPSLOCK},
        {"scrolllock", SDL_SCANCODE_SCROLLLOCK}, {"pause", SDL_SCANCODE_PAUSE},
        {"printscreen", SDL_SCANCODE_PRINTSCREEN}, {"f11", SDL_SCANCODE_F11}, {"f12", SDL_SCANCODE_F12},
        {"home", SDL_SCANCODE_HOME}, {"end", SDL_SCANCODE_END}, {"pageup", SDL_SCANCODE_PAGEUP},
        {"pagedown", SDL_SCANCODE_PAGEDOWN}, {"numlock", SDL_SCANCODE_NUMLOCKCLEAR},
    };

    for (const auto &k : keys) {
        EXPECT_EQ(Configure(std::string("right_amiga = ") + k.name + "\n"), "");
        EXPECT_EQ(Tap(k.sc), Line("key", 0x67, 0x80) + Line("key", 0xE7, 0)) << k.name;
    }
}

/* Caps Lock as an Amiga key: the lock that goes on in the host is not passed on */
TEST_F(HostInputTest, CapsLockAsAmigaKey)
{
    EXPECT_EQ(Configure("right_amiga = capslock\n"), "");
    PushKey(SDL_SCANCODE_CAPSLOCK, true, KMOD_CAPS);
    PushKey(SDL_SCANCODE_S, true, KMOD_CAPS);
    PushKey(SDL_SCANCODE_CAPSLOCK, false, KMOD_CAPS);
    PushKey(SDL_SCANCODE_S, false, KMOD_CAPS);
    EXPECT_EQ(Queued(), Line("key", 0x67, 0x80) + Line("key", 0x21, 0x80) + Line("key", 0xE7, 0) + Line("key", 0xA1, 0));
}

/* one line that says what is wrong, and the default stays */
TEST_F(HostInputTest, InvalidAmigaKeys)
{
    for (const char *wrong : {"right_amiga = ralt, altgr\n", "right_amiga =\n", "right_amiga = ralt,\n",
                              "right_amiga = f12, ralt\nleft_amiga = pause, F12\n"}) {
        std::string said = Configure(wrong);

        EXPECT_EQ(std::count(said.begin(), said.end(), '\n'), 1) << said;
        EXPECT_NE(said.find("[keyboard]"), std::string::npos) << said;
        for (const char *name : {"ralt", "capslock", "printscreen", "numlock"})
            EXPECT_NE(said.find(name), std::string::npos) << said;
        EXPECT_EQ(Tap(SDL_SCANCODE_RALT), Line("key", 0x65, 0x20) + Line("key", 0xE5, 0)) << wrong;
        EXPECT_EQ(Tap(SDL_SCANCODE_RCTRL), Line("key", 0x67, 0x80) + Line("key", 0xE7, 0)) << wrong;
        EXPECT_EQ(Tap(SDL_SCANCODE_LGUI), Line("key", 0x66, 0x40) + Line("key", 0xE6, 0)) << wrong;
        EXPECT_EQ(Tap(SDL_SCANCODE_F12), "") << wrong;
    }

    /* the other setting is not affected by a wrong name */
    EXPECT_NE(Configure("left_amiga = pause\nright_amiga = altgr\n"), "");
    EXPECT_EQ(Tap(SDL_SCANCODE_PAUSE), Line("key", 0x66, 0x40) + Line("key", 0xE6, 0));
}

/* a menu shortcut, all the way into the program */
TEST_F(HostInputTest, ChosenAmigaKeyPicksFromTheMenu)
{
    ASSERT_EQ(Configure("right_amiga = ralt\n"), "");
    ASSERT_EQ(lxa_load_program("SYS:MenuLayout", ""), 0);
    ASSERT_TRUE(WaitForWindows(1, 5000));
    RunFrames(20);
    PushKey(SDL_SCANCODE_RCTRL, true, KMOD_RCTRL);      /* no longer */
    PushKey(SDL_SCANCODE_O, true, KMOD_RCTRL);
    PushKey(SDL_SCANCODE_O, false, KMOD_RCTRL);
    PushKey(SDL_SCANCODE_RCTRL, false);
    PushKey(SDL_SCANCODE_RALT, true);
    PushKey(SDL_SCANCODE_S, true);
    PushKey(SDL_SCANCODE_S, false);
    PushKey(SDL_SCANCODE_RALT, false);
    ASSERT_TRUE(WaitForOutput("IDCMP_MENUPICK")) << GetOutput();
    RunFrames(20);
    EXPECT_NE(GetOutput().find("IDCMP_MENUPICK: Selected Save\n"), std::string::npos) << GetOutput();
    EXPECT_EQ(GetOutput().find("Open"), std::string::npos) << GetOutput();
}

/* what is held when a run ends is not held in the next one */
TEST_F(HostInputTest, NewRunForgetsHeldKeys)
{
    PushKey(SDL_SCANCODE_CAPSLOCK, true, KMOD_CAPS);
    PushKey(SDL_SCANCODE_APPLICATION, true, KMOD_CAPS);
    PushButton(SDL_BUTTON_LEFT, true);
    Queued();
    display_shutdown();             /* as lxa_shutdown() and lxa_init() do */
    ASSERT_TRUE(display_init());
    PushKey(SDL_SCANCODE_S, true);
    PushKey(SDL_SCANCODE_RCTRL, true, KMOD_RCTRL);
    EXPECT_EQ(Queued(), Line("key", 0x21, 0) + Line("key", 0x67, 0x80));
}

TEST_F(HostInputTest, HeldKeyRepeats)
{
    PushKey(SDL_SCANCODE_A, true);
    PushKey(SDL_SCANCODE_A, true, KMOD_NONE, true);
    PushKey(SDL_SCANCODE_A, true, KMOD_NONE, true);
    PushKey(SDL_SCANCODE_A, false);
    EXPECT_EQ(Queued(), Line("key", 0x20, 0) + Line("key", 0x20, kRepeat) + Line("key", 0x20, kRepeat) + Line("key", 0xA0, 0));
}

TEST_F(HostInputTest, KeysTheAmigaLacksAreDropped)
{
    for (SDL_Scancode sc : {SDL_SCANCODE_F11, SDL_SCANCODE_F12, SDL_SCANCODE_HOME, SDL_SCANCODE_END, SDL_SCANCODE_PAGEUP,
                            SDL_SCANCODE_PAGEDOWN, SDL_SCANCODE_NUMLOCKCLEAR, SDL_SCANCODE_VOLUMEUP, SDL_SCANCODE_UNKNOWN}) {
        PushKey(sc, true);
        PushKey(sc, false);
    }
    PushButton(SDL_BUTTON_X1, true);
    PushButton(SDL_BUTTON_X1, false);
    EXPECT_EQ(Queued(), "");
}

/* the sequence measured on 3.1 */
TEST_F(HostInputTest, MouseButtonQualifiers)
{
    PushMotion(20, 20);
    PushButton(SDL_BUTTON_LEFT, true, 20, 20);
    PushMotion(23, 23);
    PushKey(SDL_SCANCODE_E, true);
    PushKey(SDL_SCANCODE_E, false);
    PushButton(SDL_BUTTON_LEFT, false, 23, 23);
    PushButton(SDL_BUTTON_RIGHT, true, 23, 23);
    PushButton(SDL_BUTTON_RIGHT, false, 23, 23);
    PushButton(SDL_BUTTON_MIDDLE, true, 23, 23);
    PushButton(SDL_BUTTON_MIDDLE, false, 23, 23);
    PushKey(SDL_SCANCODE_F10, false);
    EXPECT_EQ(Queued(), Line("move", 0, kRelative) + Line("button", 0x68, kRelative | kLeft) +
                        Line("move", 0, kRelative | kLeft) + Line("key", 0x12, kRelative | kLeft) +
                        Line("key", 0x92, kRelative | kLeft) + Line("button", 0xE8, kRelative) +
                        Line("button", 0x69, kRelative | kRight) + Line("button", 0xE9, kRelative) +
                        Line("button", 0x6A, kRelative | kMiddle) + Line("button", 0xEA, kRelative) +
                        Line("key", 0xD9, kRelative));
}

/* every step of a drag arrives; an idle pointer's moves are merged */
TEST_F(HostInputTest, DragMovesAreNotMerged)
{
    PushMotion(1, 1);
    PushMotion(2, 2);
    EXPECT_EQ(Queued(), Line("move", 0, kRelative));
    PushButton(SDL_BUTTON_RIGHT, true);
    PushMotion(3, 3);
    PushMotion(4, 4);
    PushButton(SDL_BUTTON_RIGHT, false);
    EXPECT_EQ(Queued(), Line("button", 0x69, kRelative | kRight) + Line("move", 0, kRelative | kRight) +
                        Line("move", 0, kRelative | kRight) + Line("button", 0xE9, kRelative));
}

/* a fast mouse and a slow program: moves are merged before the queue is full,
 * buttons and keys always fit */
TEST_F(HostInputTest, LongDragKeepsButtonsAndKeys)
{
    std::string got;
    size_t moves = 0;

    PushButton(SDL_BUTTON_LEFT, true, 0, 0);
    for (int i = 1; i <= 1000; i++) {
        PushMotion(i, i);
        if (i % 10 == 0)
            PushKey(SDL_SCANCODE_A, i % 20 != 0);
    }
    PushButton(SDL_BUTTON_LEFT, false, 1000, 1000);
    got = Queued();
    for (size_t at = 0; (at = got.find("move", at)) != std::string::npos; at++)
        moves++;
    EXPECT_GE(moves, 50u);
    EXPECT_EQ(got.find(Line("button", 0x68, kRelative | kLeft)), 0u);
    EXPECT_NE(got.find(Line("button", 0xE8, kRelative)), std::string::npos);
    for (const char *kind : {"key 20", "key a0"}) {
        size_t keys = 0;
        for (size_t at = 0; (at = got.find(kind, at)) != std::string::npos; at++)
            keys++;
        EXPECT_EQ(keys, 50u) << kind;
    }
}

TEST_F(HostInputTest, EscapeDoesNotQuitClosingDoes)
{
    bool quit = false;
    SDL_Event e;

    PushKey(SDL_SCANCODE_ESCAPE, true);
    PushKey(SDL_SCANCODE_ESCAPE, false);
    EXPECT_EQ(Queued(&quit), Line("key", 0x45, 0) + Line("key", 0xC5, 0));
    EXPECT_FALSE(quit);

    /* what SDL sends when the last window is closed */
    SDL_zero(e);
    e.type = SDL_QUIT;
    ASSERT_EQ(SDL_PushEvent(&e), 1);
    EXPECT_EQ(Queued(&quit), Line("quit", 0, 0));
    EXPECT_TRUE(quit);
}

/* whoever takes the request from SDL, lxa ends: input.device's task polls too */
TEST_F(HostInputTest, QuitIsNotLost)
{
    SDL_Event e;

    ASSERT_EQ(lxa_load_program("SYS:TypeLine", ""), 0);
    ASSERT_TRUE(WaitForOutput("READY console")) << GetOutput();
    SDL_zero(e);
    e.type = SDL_QUIT;
    ASSERT_EQ(SDL_PushEvent(&e), 1);
    EXPECT_TRUE(display_event_pending());       /* the VBlank interrupt's question */
    ASSERT_TRUE(lxa_is_running());
    lxa_run_frames(2);
    EXPECT_FALSE(lxa_is_running());
}

/* OpenScreen() initialises the display again: a key that is waiting and a
 * request to quit must be there afterwards */
TEST_F(HostInputTest, OpeningAScreenKeepsWaitingInput)
{
    constexpr int kStep = 1000;     /* far less than a frame */
    SDL_Event e;
    int steps = 0;

    /* where in the run the first screen opens: the clock is deterministic */
    auto screen_opened = [] {
        lxa_intui_event_t ev[16];
        int n = lxa_drain_intui_events(ev, 16);

        for (int i = 0; i < n; i++)
            if (ev[i].type == LXA_INTUI_EVENT_OPEN_SCREEN)
                return true;
        return false;
    };
    ASSERT_EQ(lxa_load_program("SYS:CloneScreen", ""), 0);
    screen_opened();
    for (; steps < 100000 && lxa_is_running(); steps++) {
        lxa_run_cycles(kStep);
        if (screen_opened())
            break;
    }
    ASSERT_LT(steps, 100000);

    TearDown();
    SetUp();
    ASSERT_EQ(lxa_load_program("SYS:CloneScreen", ""), 0);
    screen_opened();
    for (int i = 0; i < steps; i++)
        lxa_run_cycles(kStep);
    ASSERT_FALSE(screen_opened());
    Queued();

    PushKey(SDL_SCANCODE_S, true);
    SDL_zero(e);
    e.type = SDL_QUIT;
    ASSERT_EQ(SDL_PushEvent(&e), 1);
    EXPECT_TRUE(display_event_pending());
    lxa_run_cycles(kStep);
    ASSERT_TRUE(screen_opened());

    bool quit = false;
    EXPECT_EQ(Queued(&quit), Line("key", 0x21, 0) + Line("quit", 0, 0));
    EXPECT_TRUE(quit);
    lxa_run_frames(2);
    EXPECT_FALSE(lxa_is_running());
}

/* the host window of a whole screen: there is no other way to close it.  The
 * second click on the close button of a window that is gone is nothing. */
TEST_F(HostInputTest, ClosingAScreensWindowQuits)
{
    bool quit = false;
    Uint32 id = 0;

    ASSERT_EQ(lxa_load_program("SYS:CloneScreen", ""), 0);
    for (EmuDeadline d(20000); !id && !d.Expired(); RunFrames(1))
        id = HostWindow("Twin of the Workbench");
    ASSERT_NE(id, 0u);
    Queued();
    PushClose(id);
    Queued(&quit);
    EXPECT_TRUE(quit);
}

TEST_F(HostInputTest, ClosingAGoneWindowIsNothing)
{
    bool quit = false;

    PushClose(12345);
    EXPECT_EQ(Queued(&quit), "");
    EXPECT_FALSE(quit);
}

/* the whole way from SDL into a program: by console.device, by a string gadget
 * and by the close button of one of two windows */
void AcuteA()       /* the dead key Alt-f, then a */
{
    PushKey(SDL_SCANCODE_LALT, true, KMOD_LALT);
    PushKey(SDL_SCANCODE_F, true, KMOD_LALT);
    PushKey(SDL_SCANCODE_F, false, KMOD_LALT);
    PushKey(SDL_SCANCODE_LALT, false);
    PushKey(SDL_SCANCODE_A, true);
    PushKey(SDL_SCANCODE_A, false);
}

/* CIA-A's keyboard register: the host delivers a short press as down and up
 * at once, all the same a program that polls sees both.  The values and the
 * rest of the output are 3.1's (golden KeyReg/interactive-keyreg). */
TEST_F(HostInputTest, KeysInTheHardwareRegister)
{
    static const SDL_Scancode first[] = {SDL_SCANCODE_UP, SDL_SCANCODE_RETURN, SDL_SCANCODE_ESCAPE};

    ASSERT_EQ(lxa_load_program("SYS:Tests/Devices/KeyReg", ""), 0);
    ASSERT_TRUE(WaitForOutput("READY 1")) << GetOutput();
    EXPECT_NE(GetOutput().find("no key pressed yet: 02\nafter a key written to input.device: 02\n"),
              std::string::npos) << GetOutput();
    RunFrames(10);
    for (SDL_Scancode sc : first) {
        PushKey(sc, true);
        PushKey(sc, true, KMOD_NONE, true);     /* the host's repeat is none of the keyboard's */
        PushKey(sc, false);
    }
    ASSERT_TRUE(WaitForOutput("READY 2")) << GetOutput();
    EXPECT_NE(GetOutput().find("seen: 67 66 77 76 75 74\nlater: 74\n"), std::string::npos) << GetOutput();
    RunFrames(10);
    PushKey(SDL_SCANCODE_ESCAPE, true);
    PushKey(SDL_SCANCODE_ESCAPE, false);
    ASSERT_TRUE(WaitForOutput("DONE")) << GetOutput();
    EXPECT_NE(GetOutput().find("READY 2\nseen: 75 74\nlater: 74\n"), std::string::npos) << GetOutput();
}

/* the mouse's bits in $BFE001 and $DFF016, as one number: 1 left, 2 right, 4 middle */
int HeldInHardware()
{
    int pot = lxa_peek16(0xdff016);

    return (lxa_peek8(0xbfe001) & 0x40 ? 0 : 1) | (pot & 0x400 ? 0 : 2) | (pot & 0x100 ? 0 : 4);
}

/* the registers follow the events as they are delivered; 3.1's values for a
 * program are in the golden MouseHardware/interactive-mouse_hardware */
TEST_F(HostInputTest, MouseInTheHardwareRegisters)
{
    static const struct { int button, held; } buttons[] = {{SDL_BUTTON_LEFT, 1}, {SDL_BUTTON_RIGHT, 2}, {SDL_BUTTON_MIDDLE, 4}};

    ASSERT_EQ(lxa_load_program("SYS:Tests/Devices/MouseHardware", ""), 0);
    ASSERT_TRUE(WaitForOutput("Ready")) << GetOutput();
    EXPECT_EQ(HeldInHardware(), 0);
    for (auto b : buttons) {
        PushButton(b.button, true, 100, 80);
        display_poll_events();
        EXPECT_EQ(HeldInHardware(), 0) << "input.device does not have the event yet";
        RunFrames(5);
        EXPECT_EQ(HeldInHardware(), b.held);
        PushButton(b.button, false, 5000, 5000);        /* outside of the window */
        RunFrames(2);
        EXPECT_EQ(HeldInHardware(), 0);
    }
    /* a tap: down and up at once; the program polls once a frame */
    PushButton(SDL_BUTTON_LEFT, true, 100, 80);
    PushButton(SDL_BUTTON_LEFT, false, 100, 80);
    RunFrames(4);
    EXPECT_EQ(HeldInHardware(), 0);
    PushClose(HostWindow("Mouse Hardware"));
    ASSERT_TRUE(WaitForOutput("message")) << GetOutput();
    RunFrames(10);
    EXPECT_NE(GetOutput().find("hardware: left 1 right 0 middle 0\nhardware: left 0 right 0 middle 0\n"
                               "hardware: left 0 right 1 middle 0\nhardware: left 0 right 0 middle 0\n"
                               "hardware: left 0 right 0 middle 1\nhardware: left 0 right 0 middle 0\n"
                               "hardware: left 1 right 0 middle 0\nhardware: left 0 right 0 middle 0\nmessage"),
              std::string::npos) << GetOutput();
}

TEST_F(HostInputTest, MouseCountersInTheHardware)
{
    int before, after;

    PushMotion(20, 20);
    Queued();
    before = lxa_peek16(0xdff00a);
    PushMotion(27, 17);
    Queued();
    after = lxa_peek16(0xdff00a);
    EXPECT_EQ((after - before) & 0xff, 7);
    EXPECT_EQ(((after >> 8) - (before >> 8)) & 0xff, 0xfd);
}

/* another program got the release while it had the focus */
TEST_F(HostInputTest, ButtonReleasedElsewhere)
{
    PushMotion(20, 20);
    PushButton(SDL_BUTTON_LEFT, true, 20, 20);
    Queued();
    PushWindowEvent(SDL_WINDOWEVENT_FOCUS_LOST);
    EXPECT_EQ(Queued(), "") << "it is still held";
    EXPECT_EQ(HeldInHardware(), 1);
    PushWindowEvent(SDL_WINDOWEVENT_FOCUS_GAINED);
    EXPECT_EQ(Queued(), Line("button", 0xE8, kRelative));
    PushWindowEvent(SDL_WINDOWEVENT_ENTER);
    PushButton(SDL_BUTTON_LEFT, false, 20, 20);
    EXPECT_EQ(Queued(), "") << "one release only";
}

TEST_F(HostInputTest, TypedLineReachesTheProgram)
{
    const std::string text = "writeln('a;b'); {x} [1..2] = \"q\"";

    ASSERT_EQ(lxa_load_program("SYS:TypeLine", ""), 0);
    ASSERT_TRUE(WaitForOutput("READY console")) << GetOutput();
    RunFrames(20);
    Type(text);
    AcuteA();
    Type("\n");
    ASSERT_TRUE(WaitForOutput("READY gadget")) << GetOutput();
    RunFrames(20);
    Type(text);
    AcuteA();
    Type("\n");
    ASSERT_TRUE(WaitForOutput("gadget [")) << GetOutput();
    EXPECT_NE(GetOutput().find("console [" + text + "\xe1]"), std::string::npos) << GetOutput();
    EXPECT_NE(GetOutput().find("gadget [" + text + "\xe1]"), std::string::npos) << GetOutput();
    ASSERT_TRUE(WaitForOutput("READY close")) << GetOutput();
    RunFrames(20);
    PushClose(HostWindow("Type into the gadget"));
    ASSERT_TRUE(WaitForOutput("closed [")) << GetOutput();
    EXPECT_NE(GetOutput().find("closed [Type into the gadget]"), std::string::npos) << GetOutput();
}

int main(int argc, char **argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
