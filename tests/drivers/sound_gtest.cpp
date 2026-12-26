/**
 * sound_gtest.cpp - Phase 279: lxa's own mix of Paula's channels
 *
 * PlaySound plays the same three half seconds through Paula's registers and
 * through audio.device; the mix goes to a WAV file (LXA_AUDIO_FILE), which is
 * measured here.  Nothing is ever played.
 */

#include "lxa_test.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <unistd.h>

using namespace lxa::testing;

static const double kRate = 48000;

class SoundTest : public LxaTest {
protected:
    std::string dir;

    void SetUp() override
    {
        char t[] = "/tmp/lxa_sound_XXXXXX";
        ASSERT_NE(mkdtemp(t), nullptr);
        dir = t;
        LxaTest::SetUp();
    }

    void TearDown() override
    {
        LxaTest::TearDown();
        unsetenv("LXA_AUDIO_FILE");
        system(("rm -rf " + dir).c_str());
    }

    /* the file is complete when lxa has shut down: starts lxa again */
    std::string Play(const char *how, const std::string &name)
    {
        std::string path = dir + "/" + name;
        setenv("LXA_AUDIO_FILE", path.c_str(), 1);
        EXPECT_EQ(RunProgram("SYS:Tests/Devices/PlaySound", how, 20000), 0) << GetOutput();
        LxaTest::TearDown();
        unsetenv("LXA_AUDIO_FILE");
        LxaTest::SetUp();
        std::ifstream f(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }

    static int At(const std::string &wav, size_t frame, int side)
    {
        const unsigned char *p = (const unsigned char *)wav.data() + 44 + 4 * frame + 2 * side;
        return (int16_t)(p[0] | p[1] << 8);
    }

    struct Part { double hz, peak; };

    static Part Measure(const std::string &wav, int side, double from, double to)
    {
        Part r = { 0, 0 };
        double first = -1, last = 0;
        int n = 0;
        size_t b = (size_t)(to * kRate);
        if (wav.size() < 44 + 4 * b)
            return r;
        for (size_t i = (size_t)(from * kRate) + 1; i < b; i++) {
            int x = At(wav, i - 1, side), y = At(wav, i, side);
            r.peak = std::max(r.peak, (double)std::abs(y));
            if (x < 0 && y >= 0) {
                last = i - 1 + (double)x / (x - y);
                if (first < 0)
                    first = last;
                else
                    n++;
            }
        }
        r.hz = n ? n * kRate / (last - first) : 0;
        return r;
    }

    /* the times leave out the edges: a reply comes up to a frame late */
    static void Check(const std::string &wav)
    {
        const double a = 3546895.0 / 32 / 254, b = 3546895.0 / 32 / 400;
        const double full = 100.0 / 128 * 0.89 / 2 * 32768;
        ASSERT_GT(wav.size(), 44u + 4 * (size_t)(1.6 * kRate));
        EXPECT_EQ(wav.substr(0, 4), "RIFF");
        EXPECT_EQ(wav.substr(36, 4), "data");

        Part p = Measure(wav, 0, 0.02, 0.48);
        EXPECT_NEAR(p.hz, a, 0.1);
        EXPECT_NEAR(p.peak, full, full * 0.2);
        EXPECT_EQ(Measure(wav, 1, 0.02, 0.48).peak, 0);

        p = Measure(wav, 1, 0.56, 0.98);
        EXPECT_NEAR(p.hz, b, 0.1);
        EXPECT_NEAR(p.peak, full / 2, full * 0.1);
        EXPECT_EQ(Measure(wav, 0, 0.56, 0.98).hz, 0);

        EXPECT_NEAR(Measure(wav, 0, 1.08, 1.45).hz, a, 0.1);
        EXPECT_NEAR(Measure(wav, 1, 1.08, 1.45).hz, b, 0.1);

        /* the end: the last samples stay on the output */
        size_t n = (wav.size() - 44) / 4;
        for (int side = 0; side < 2; side++)
            for (size_t i = n - 2400; i < n; i++)
                ASSERT_EQ(At(wav, i, side), At(wav, n - 1, side));
    }
};

TEST_F(SoundTest, Registers)
{
    Check(Play("registers", "a.wav"));
}

TEST_F(SoundTest, AudioDevice)
{
    std::string wav = Play("device", "a.wav");
    Check(wav);
    /* the queued write follows without a gap: the tone keeps its phase */
    EXPECT_NEAR(Measure(wav, 0, 0.2, 0.3).hz, 3546895.0 / 32 / 254, 0.2);
}

TEST_F(SoundTest, SameProgramSameBytes)
{
    std::string a = Play("registers", "a.wav"), b = Play("registers", "b.wav");
    ASSERT_GT(a.size(), 44u);
    EXPECT_TRUE(a == b);
}

TEST_F(SoundTest, NoSoundDeviceUnlessAskedFor)
{
    /* SDL's disk driver would create the file when a device is opened */
    std::string raw = dir + "/played";
    setenv("SDL_AUDIODRIVER", "disk", 1);
    setenv("SDL_AUDIO_DRIVER", "disk", 1);
    setenv("SDL_DISKAUDIOFILE", raw.c_str(), 1);
    setenv("SDL_AUDIO_DISK_OUTPUT_FILE", raw.c_str(), 1);
    EXPECT_EQ(RunProgram("SYS:Tests/Devices/PlaySound", "registers", 20000), 0) << GetOutput();
    EXPECT_NE(access(raw.c_str(), F_OK), 0);
    Play("registers", "a.wav");
    EXPECT_NE(access(raw.c_str(), F_OK), 0);
}

int main(int argc, char **argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
