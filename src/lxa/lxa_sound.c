/*
 * lxa_sound.c - Paula's sound on the host (Phase 279): the emulated time for
 * lxa_paula.c, and where its mix goes.
 *
 * Everything runs on the emulation's thread, which alone reads emulated
 * memory; the host's sound thread only takes finished frames from a buffer.
 * Nothing runs in the background: the channels are brought up to date when
 * a program touches them, when the CPU takes an interrupt (its handler may
 * change the samples) and from the run loops.
 *
 * This is the only clock of what is played: audio.device asks here how far
 * its writes are (sound_progress()).  So a write comes back when its last
 * sample has been taken from memory, also after the time that opening a
 * device takes, which is not counted, or a stop of the process.
 *
 * On the virtual clock the mix depends on emulated cycles only.  On the
 * host's clock the sound follows the time of day; the sound card's clock
 * differs a little, so the mix is made up to 0.3 % faster or slower to keep
 * the buffer at its level.
 *
 * The mix is written to a file (config_get_audio_file()), or played, or
 * dropped.  Either output is opened by the first sound that is not silent.
 */

#include "lxa_internal.h"

#include <stdatomic.h>
#include <time.h>

#include "lxa_paula.h"
#include "lxa_sound.h"
#include "lxa_vclock.h"

#define NS              1000000000ull
/* A CPU faster than the real one waits by emulated cycles: they may run
 * this far ahead of the host's clock. */
#define AHEAD_NS        2000000ull

static paula_t  s_paula;
static bool     s_ready;
static bool     s_led_dim;
static uint64_t s_ns, s_cycles;         /* host's clock: the time given out last */
static uint64_t s_ns_start, s_ns_lost;  /* ... at the first use, and not counted */

static FILE    *s_wav;
static uint32_t s_wav_bytes;
static uint32_t s_wav_told;             /* the length in the header */

#ifdef SDL2_FOUND
static SDL_AudioDeviceID s_device;
#endif
static bool     s_to_device;

/* ------------------------------------------------------------------ */
/* the time                                                           */
/* ------------------------------------------------------------------ */

static uint64_t host_ns(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * NS + (uint64_t)ts.tv_nsec;
}

static uint64_t to_clocks(uint64_t t, uint64_t hz)
{
    return t / hz * PAULA_HZ + t % hz * PAULA_HZ / hz;
}

static uint64_t clocks_now(void)
{
    uint64_t cycles = vclock_cycles(), hz = vclock_cpu_hz(), wall, ns;

    if (vclock_deterministic())
        return to_clocks(cycles, hz);

    wall = host_ns() - s_ns_lost;
    if (!s_ns_start)
        s_ns_start = s_ns = wall;
    ns = s_ns;
    if (cycles > s_cycles)
        ns += cycles - s_cycles < hz ? (cycles - s_cycles) * NS / hz : NS;
    s_cycles = cycles;
    if (ns > wall + AHEAD_NS)
        ns = wall + AHEAD_NS;
    if (ns < wall)
        ns = wall;
    if (ns > s_ns)
        s_ns = ns;
    return to_clocks(s_ns - s_ns_start, NS);
}

/* ------------------------------------------------------------------ */
/* the buffer for the host's sound thread: one writer, one reader     */
/* ------------------------------------------------------------------ */

#define BUFFER          16384           /* frames, a power of two */
/* With more than this the sound would stay late: it starts anew. */
#define BUFFER_MOST     (SOUND_TARGET + 1920)
#define FADE            240             /* frames: 5 ms */

static int16_t     s_buf[BUFFER][2];
static atomic_uint s_put, s_got;        /* frames ever written and read */
static atomic_int  s_level;             /* of the buffer, * 256 */
static int         s_gain;              /* reader: 0..FADE */
static bool        s_dry;               /* reader: waits for the buffer to fill */
static int16_t     s_last[2];

void sound_buffer_reset(void)
{
    atomic_store(&s_put, 0);
    atomic_store(&s_got, 0);
    atomic_store(&s_level, SOUND_TARGET * 256);
    s_gain = 0;
    s_dry = true;
    s_last[0] = s_last[1] = 0;
}

void sound_buffer_put(const int16_t *frames, int n)
{
    unsigned put = atomic_load_explicit(&s_put, memory_order_relaxed);
    unsigned got = atomic_load_explicit(&s_got, memory_order_acquire);

    for (int i = 0; i < n && put - got < BUFFER; i++, put++)
        memcpy(s_buf[put % BUFFER], frames + 2 * i, sizeof(s_buf[0]));
    atomic_store_explicit(&s_put, put, memory_order_release);
}

void sound_buffer_get(int16_t *frames, int n)
{
    unsigned got = atomic_load_explicit(&s_got, memory_order_relaxed);
    unsigned have = atomic_load_explicit(&s_put, memory_order_acquire) - got;
    int level;

    for (int i = 0; i < n; i++) {
        unsigned want = (unsigned)(SOUND_TARGET + n - i);

        if (s_dry && !s_gain && have >= want) {
            /* a late emulation brings all it has missed at once */
            got += have - want;
            have = want;
            s_dry = false;
        }
        if (!have || have > want + BUFFER_MOST - SOUND_TARGET)
            s_dry = true;
        if (!s_dry) {
            memcpy(s_last, s_buf[got++ % BUFFER], sizeof(s_last));
            have--;
            s_gain += s_gain < FADE;
        } else {
            s_gain -= s_gain > 0;       /* the last value fades out */
        }
        frames[2 * i] = (int16_t)(s_last[0] * s_gain / FADE);
        frames[2 * i + 1] = (int16_t)(s_last[1] * s_gain / FADE);
    }
    atomic_store_explicit(&s_got, got, memory_order_release);
    level = atomic_load_explicit(&s_level, memory_order_relaxed);
    atomic_store_explicit(&s_level, level + ((int)have * 256 - level) / 64,
                          memory_order_relaxed);
}

int sound_buffer_level(void)
{
    return atomic_load_explicit(&s_level, memory_order_relaxed) / 256;
}

/* ------------------------------------------------------------------ */
/* the outputs                                                        */
/* ------------------------------------------------------------------ */

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

/* the header, again when the length is known */
static void wav_header(void)
{
    uint8_t h[44] = "RIFF....WAVEfmt ....\1\0\2\0........\4\0\20\0data....";

    put32(h + 4, 36 + s_wav_bytes);
    put32(h + 16, 16);
    put32(h + 24, PAULA_RATE);
    put32(h + 28, PAULA_RATE * 4);
    put32(h + 40, s_wav_bytes);
    s_wav_told = s_wav_bytes;
    fseek(s_wav, 0, SEEK_SET);
    fwrite(h, 1, sizeof(h), s_wav);
}

static void wav_put(const int16_t *frames, int n)
{
    uint8_t b[PAULA_BLOCK * 4];

    if (s_wav_bytes > 0x7fffffffu)      /* 3 hours: enough, and the header holds it */
        return;
    for (int i = 0; i < 2 * n; i++) {
        b[2 * i] = (uint8_t)frames[i];
        b[2 * i + 1] = (uint8_t)((uint16_t)frames[i] >> 8);
    }
    s_wav_bytes += (uint32_t)(4 * n * (int)fwrite(b, (size_t)(4 * n), 1, s_wav));
    /* a run that is killed leaves a file that can be played */
    if (s_wav_bytes >= s_wav_told + PAULA_RATE * 4) {
        wav_header();
        fseek(s_wav, 0, SEEK_END);
        fflush(s_wav);
    }
}

#ifdef SDL2_FOUND
static void device_get(void *user, Uint8 *stream, int len)
{
    (void)user;
    sound_buffer_get((int16_t *)(void *)stream, len / 4);
}

static bool device_open(void)
{
    SDL_AudioSpec want = {
        .freq = PAULA_RATE, .format = AUDIO_S16SYS, .channels = 2,
        .samples = 512, .callback = device_get,
    };
    sigset_t alarm, before;

    /* the VBlank timer neither disturbs the host's sound system nor, later,
     * its threads */
    sigemptyset(&alarm);
    sigaddset(&alarm, SIGALRM);
    pthread_sigmask(SIG_BLOCK, &alarm, &before);
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
        s_device = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (s_device)
        SDL_PauseAudioDevice(s_device, 0);
    pthread_sigmask(SIG_SETMASK, &before, NULL);
    return s_device != 0;
}
#endif

static paula_sink_t s_test_sink;
static unsigned     s_test_open_ms;

void sound_test_device(paula_sink_t sink, unsigned open_ms)
{
    s_test_sink = sink;
    s_test_open_ms = open_ms;
}

static void sound_starts(void)
{
    const char *path = config_get_audio_file();
    uint64_t t = host_ns();

    paula_set_rate(&s_paula, PAULA_RATE);
    if (path) {
        s_wav = fopen(path, "wb");
        if (!s_wav) {
            lxa_error("cannot write the sound to %s: %s", path, strerror(errno));
            return;
        }
        s_wav_bytes = 0;
        wav_header();
        paula_set_sink(&s_paula, wav_put);
        return;
    }
    if (s_test_sink) {
        while (host_ns() - t < s_test_open_ms * 1000000ull)
            ;
        paula_set_sink(&s_paula, s_test_sink);
        s_ns_lost += host_ns() - t;
        return;
    }
    if (!config_get_audio_enabled())
        return;
#ifdef SDL2_FOUND
    bool opened;

    sound_buffer_reset();
    opened = device_open();
    /* the first note is late by this, not cut */
    s_ns_lost += host_ns() - t;
    if (!opened) {
        LPRINTF(LOG_WARNING, "lxa: no sound: %s\n", SDL_GetError());
        return;
    }
    s_to_device = true;
    paula_set_sink(&s_paula, sound_buffer_put);
#else
    (void)t;
#endif
}

/* ------------------------------------------------------------------ */

static void update(void)
{
    uint64_t now;

    if (!s_ready) {
        paula_init(&s_paula, g_ram, RAM_SIZE, &g_intreq);
        s_paula.sound_starts = sound_starts;
        s_paula.separation = config_get_audio_separation();
        s_paula.filter = !s_led_dim;
        s_ready = true;
    }
    now = clocks_now();
    /* After a stop of the whole process only the last second is mixed; the
     * buffer drops most of that, too. */
    if (!vclock_deterministic() && now > s_paula.now + PAULA_HZ)
        paula_skip(&s_paula, now - PAULA_HZ);
    paula_run(&s_paula, now);
}

void sound_poll(void)
{
    /* nothing to do, for most programs from start to end */
    if (!s_ready || (!s_paula.sink && !paula_busy(&s_paula)))
        return;
    update();
    if (!s_to_device)
        return;
    paula_flush(&s_paula);
    if (!vclock_deterministic()) {
        double off = (double)(SOUND_TARGET - sound_buffer_level()) / SOUND_TARGET;

        off = off > 1 ? 1 : off < -1 ? -1 : off;
        paula_set_rate(&s_paula, PAULA_RATE * (1 + 0.003 * off));
    }
}

bool sound_busy(void)
{
    return s_ready && paula_busy(&s_paula);
}

static uint64_t next_request(uint16_t channels)
{
    uint64_t next = UINT64_MAX;

    for (int i = 0; s_ready && i < PAULA_CHANNELS; i++)
        if (channels & (0x0080u << i)) {
            uint64_t t = paula_next_request(&s_paula, i);
            if (t < next)
                next = t;
        }
    return next;
}

uint64_t sound_request_cycle(uint16_t channels)
{
    uint64_t next = next_request(channels), hz = vclock_cpu_hz();

    if (next == UINT64_MAX)
        return next;
    return next / PAULA_HZ * hz + (next % PAULA_HZ * hz + PAULA_HZ - 1) / PAULA_HZ;
}

uint64_t sound_request_us(uint16_t channels)
{
    uint64_t next = next_request(channels);

    if (next == UINT64_MAX)
        return next;
    return next > s_paula.now ? (next - s_paula.now) * 1000000u / PAULA_HZ + 1 : 0;
}

void sound_audio_register(uint16_t reg, uint16_t value)
{
    update();
    paula_write(&s_paula, reg - 0x0a0u, value);
}

void sound_adkcon(uint16_t adkcon)
{
    update();
    paula_adkcon(&s_paula, adkcon);
}

void sound_dmacon(uint16_t before, uint16_t now)
{
    uint16_t was = before & 0x0200 ? before & 15 : 0;
    uint16_t is = now & 0x0200 ? now & 15 : 0;

    if (was == is)
        return;
    update();
    for (int i = 0; i < PAULA_CHANNELS; i++)
        if ((was ^ is) & (1u << i))
            paula_dma(&s_paula, i, (is >> i) & 1);
}

void sound_led(bool bright)
{
    if (s_ready)
        update();
    s_paula.filter = bright;
    s_led_dim = !bright;
}

bool sound_play(int channel, uint32_t data, uint32_t length, uint32_t cycles,
                uint16_t period, uint16_t volume)
{
    update();
    return paula_play(&s_paula, channel, data, length, cycles, period, volume);
}

uint32_t sound_progress(int channel)
{
    bool playing;
    uint32_t n;

    update();
    n = paula_progress(&s_paula, channel, &playing);
    return n << 1 | playing;
}

bool sound_stop(int channel, bool queued_only)
{
    update();
    return paula_stop(&s_paula, channel, queued_only);
}

void sound_shutdown(void)
{
    if (s_ready && s_paula.sink) {
        update();
        paula_flush(&s_paula);
    }
    if (s_wav) {
        wav_header();
        fclose(s_wav);
    }
#ifdef SDL2_FOUND
    if (s_device) {
        /* nothing more comes: the buffer plays to its end and fades out */
        SDL_Delay((SOUND_TARGET + FADE) * 1000 / PAULA_RATE + 25);
        SDL_CloseAudioDevice(s_device);
    }
    s_device = 0;
#endif
    s_wav = NULL;
    s_to_device = false;
    s_ready = false;
    s_ns = s_cycles = s_ns_start = s_ns_lost = 0;
}
