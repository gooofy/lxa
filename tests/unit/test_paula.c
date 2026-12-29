/*
 * test_paula.c - Paula's channels, their mix, and the buffer to the host's
 * sound thread (Phase 279).  The expected behaviour is the Hardware
 * Reference Manual's and what the probes exec/audioirq and exec/audioloop
 * saw on AmigaOS 3.1.
 */

#include "unity.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdio.h>

#include "config.h"
#include "lxa_paula.h"
#include "lxa_sound.h"

#define RATE  PAULA_RATE
#define CHIP  0x10000u
#define SQUARE 0x1000u          /* 32 samples: 16 * 100, 16 * -100 */
#define SILENCE 0x8000
#define SINE   0x2000u          /* 32 samples */

/* lxa_sound.c belongs to the emulator */
uint8_t  g_ram[2 * 1024 * 1024];
uint16_t g_intreq;
bool     vclock_deterministic(void) { return true; }
uint64_t vclock_cycles(void) { return 0; }
uint32_t vclock_cpu_hz(void) { return 25000000; }

static paula_t  p;
static uint8_t  chip[CHIP];
static uint16_t intreq;
static uint64_t now;
static int16_t *out;
static int      frames, room;

static void sink(const int16_t *f, int n)
{
    if (frames + n > room) {
        room = 2 * (frames + n);
        out = realloc(out, (size_t)room * 4);
    }
    memcpy(out + 2 * frames, f, (size_t)n * 4);
    frames += n;
}

void setUp(void)
{
    memset(chip, 0, sizeof(chip));
    for (int i = 0; i < 32; i++) {
        chip[SQUARE + i] = (uint8_t)(i < 16 ? 100 : -100);
        chip[SINE + i] = (uint8_t)(int8_t)lrint(100 * sin(2 * M_PI * i / 32));
    }
    intreq = 0;
    now = 0;
    frames = 0;
    paula_init(&p, chip, CHIP, &intreq);
    p.filter = false;
    paula_set_sink(&p, sink);
}

void tearDown(void)
{
}

static void run(uint64_t clocks)
{
    now += clocks;
    paula_run(&p, now);
}

/* DMA that has been switched on starts there */
static void run_to_next_line(void)
{
    run(227 - now % 227);
}

static void run_seconds(double s)
{
    run((uint64_t)(s * PAULA_HZ));
    paula_flush(&p);
}

static void registers(int ch, uint32_t lc, uint16_t words, uint16_t per, uint16_t vol)
{
    unsigned r = (unsigned)ch << 4;

    paula_write(&p, r, (uint16_t)(lc >> 16));
    paula_write(&p, r + 2, (uint16_t)lc);
    paula_write(&p, r + 4, words);
    paula_write(&p, r + 6, per);
    paula_write(&p, r + 8, vol);
}

/* rising zero crossings, with the time between the first and the last */
static double pitch(int side, int from, int to)
{
    double first = -1, last = 0;
    int n = 0;

    for (int i = from + 1; i < to; i++) {
        double a = out[2 * (i - 1) + side], b = out[2 * i + side];
        if (a < 0 && b >= 0) {
            last = i - 1 + a / (a - b);
            if (first < 0)
                first = last;
            else
                n++;
        }
    }
    return n ? n * (double)RATE / (last - first) : 0;
}

static double rms(int side, int from, int to)
{
    double sum = 0;

    for (int i = from; i < to; i++)
        sum += (double)out[2 * i + side] * out[2 * i + side];
    return sqrt(sum / (to - from));
}

/* the amplitude of one frequency */
static double tone(int side, double hz, int from, int to)
{
    double re = 0, im = 0, sum = 0;

    for (int i = from; i < to; i++) {
        double w = 0.5 - 0.5 * cos(2 * M_PI * (i - from) / (to - from));
        re += w * out[2 * i + side] * cos(2 * M_PI * hz * i / RATE);
        im += w * out[2 * i + side] * sin(2 * M_PI * hz * i / RATE);
        sum += w;
    }
    return 2 * sqrt(re * re + im * im) / sum;
}

static void test_pitch(void)
{
    static const uint16_t per[] = { 124, 254, 428, 1000 };

    for (int i = 0; i < 4; i++) {
        setUp();
        registers(0, SQUARE, 16, per[i], 64);
        paula_dma(&p, 0, true);
        run_seconds(1);
        TEST_ASSERT_INT_WITHIN(1, RATE, frames);
        TEST_ASSERT_FLOAT_WITHIN(0.05, (double)PAULA_HZ / 32 / per[i], pitch(0, 100, frames));
    }
}

static void test_each_channel_has_its_side(void)
{
    static const int side[4] = { 0, 1, 1, 0 };

    for (int ch = 0; ch < 4; ch++) {
        setUp();
        registers(ch, SQUARE, 16, 400, 64);
        paula_dma(&p, ch, true);
        run_seconds(0.2);
        TEST_ASSERT_TRUE(rms(side[ch], 0, frames) > 10000);
        TEST_ASSERT_TRUE(rms(!side[ch], 0, frames) == 0);
    }
}

static void test_separation(void)
{
    p.separation = 0;
    registers(0, SQUARE, 16, 400, 64);
    paula_dma(&p, 0, true);
    run_seconds(0.2);
    TEST_ASSERT_TRUE(rms(0, 0, frames) > 5000);
    TEST_ASSERT_EQUAL_INT((int)rms(0, 0, frames), (int)rms(1, 0, frames));
}

static void test_volume(void)
{
    double full;

    registers(1, SINE, 16, 400, 64);
    paula_dma(&p, 1, true);
    run_seconds(0.5);
    full = rms(1, 2000, frames);
    paula_write(&p, 0x18, 16);
    run_seconds(0.5);
    TEST_ASSERT_FLOAT_WITHIN(full * 0.01, full / 4, rms(1, frames - 20000, frames));
    paula_write(&p, 0x18, 0x7f);            /* bit 6: 64, whatever follows */
    run_seconds(0.5);
    TEST_ASSERT_FLOAT_WITHIN(full * 0.01, full, rms(1, frames - 20000, frames));
}

static void test_registers_are_taken_when_the_last_word_begins(void)
{
    for (int i = 0; i < 64; i++)
        chip[0x3000 + i] = i < 32 ? 50 : 20;
    registers(0, 0x3000, 16, 200, 64);
    paula_dma(&p, 0, true);
    run_to_next_line();
    TEST_ASSERT_EQUAL_HEX16(0x80, intreq);
    intreq = 0;
    run(30 * 200 - 1);
    TEST_ASSERT_EQUAL_HEX16(0, intreq);
    paula_write(&p, 0x2, 0x3020);           /* the second half next */
    run(1);
    TEST_ASSERT_EQUAL_HEX16(0x80, intreq);
    paula_write(&p, 0x2, 0x3000);           /* too late for this round */
    run(2 * 200 - 1);
    TEST_ASSERT_EQUAL_INT(50 * 64, p.ch[0].level);
    run(1);
    TEST_ASSERT_EQUAL_INT(20 * 64, p.ch[0].level);
    run(32 * 200);
    TEST_ASSERT_EQUAL_INT(50 * 64, p.ch[0].level);
}

static void test_a_new_period_counts_from_the_next_sample(void)
{
    registers(0, 0x3000, 100, 400, 64);
    chip[0x3001] = 1;
    chip[0x3002] = 2;
    paula_dma(&p, 0, true);
    run_to_next_line();
    run(100);
    paula_write(&p, 0x6, 200);
    run(299);
    TEST_ASSERT_EQUAL_INT(0, p.ch[0].sample);
    run(1);
    TEST_ASSERT_EQUAL_INT(1, p.ch[0].sample);
    run(200);
    TEST_ASSERT_EQUAL_INT(2, p.ch[0].sample);
}

static void test_dma_off_holds_the_last_sample(void)
{
    chip[0x3000] = 10;
    chip[0x3001] = 30;
    registers(0, 0x3000, 1, 500, 64);
    paula_dma(&p, 0, true);
    run_to_next_line();
    run(100);
    paula_dma(&p, 0, false);                /* the request still waits */
    run(900);
    TEST_ASSERT_FALSE(paula_busy(&p));
    run_seconds(0.1);
    TEST_ASSERT_EQUAL_INT(30 * 64, p.ch[0].level);
    TEST_ASSERT_INT_WITHIN(1, 30 * 64 * 1837 / 1024, out[2 * (frames - 1)]);
}

static void test_one_more_request_after_dma_off(void)
{
    registers(0, 0x3000, 100, 500, 64);
    paula_dma(&p, 0, true);
    run_to_next_line();
    run(100);
    paula_dma(&p, 0, false);
    intreq = 0;
    run(899);
    TEST_ASSERT_EQUAL_HEX16(0, intreq);
    run(1);
    TEST_ASSERT_EQUAL_HEX16(0x80, intreq);
    TEST_ASSERT_TRUE(paula_busy(&p));
    run(1000);
    TEST_ASSERT_FALSE(paula_busy(&p));
}

static void test_dma_starts_with_the_next_line(void)
{
    registers(0, SQUARE, 16, 1, 64);
    run(300);
    paula_dma(&p, 0, true);
    paula_write(&p, 0x6, 400);  /* in time for the first word */
    run(153);
    TEST_ASSERT_EQUAL_HEX16(0, intreq);
    TEST_ASSERT_EQUAL_INT(0, p.ch[0].sample);
    TEST_ASSERT_TRUE(paula_busy(&p));
    run(1);
    TEST_ASSERT_EQUAL_HEX16(0x80, intreq);
    TEST_ASSERT_EQUAL_INT(100, p.ch[0].sample);
    TEST_ASSERT_TRUE(p.ch[0].next == now + 400);

    /* off again before it has started: nothing happens */
    paula_dma(&p, 1, true);
    paula_dma(&p, 1, false);
    run_to_next_line();
    TEST_ASSERT_EQUAL_HEX16(0x80, intreq);
}

/* the request comes exactly when it was foretold */
static void check_next_request(void)
{
    uint64_t next;

    intreq = 0;
    next = paula_next_request(&p, 0);
    TEST_ASSERT_TRUE(next > now && next != UINT64_MAX);
    run(next - now - 1);
    TEST_ASSERT_EQUAL_HEX16(0, intreq);
    run(1);
    TEST_ASSERT_EQUAL_HEX16(0x80, intreq);
}

static void test_next_request_is_foretold(void)
{
    TEST_ASSERT_TRUE(paula_next_request(&p, 0) == UINT64_MAX);
    paula_write(&p, 0x2, SQUARE);
    paula_write(&p, 0x4, 5);
    paula_write(&p, 0x6, 300);
    paula_dma(&p, 0, true);
    check_next_request();
    check_next_request();
    run(100);                   /* in the first byte of a word */
    check_next_request();
    run(400);                   /* in the second */
    check_next_request();
    paula_write(&p, 0x6, 1);    /* the shortest period of DMA */
    check_next_request();
    check_next_request();
    paula_write(&p, 0x6, 300);
    paula_dma(&p, 0, false);
    check_next_request();
    check_next_request();
    run(700);                   /* nobody answered: the channel ends */
    TEST_ASSERT_TRUE(paula_next_request(&p, 0) == UINT64_MAX);
}

static void test_restart(void)
{
    for (int i = 0; i < 32; i++)
        chip[0x3000 + i] = (uint8_t)i;

    registers(0, 0x3000, 16, 400, 64);
    paula_dma(&p, 0, true);
    run_to_next_line();
    run(6 * 400 + 100);
    TEST_ASSERT_EQUAL_INT(6, p.ch[0].sample);

    /* period 2: this sample to its end, the second at once, then silence */
    paula_dma(&p, 0, false);
    paula_write(&p, 0x6, 2);
    run(299);
    TEST_ASSERT_EQUAL_INT(6, p.ch[0].sample);
    run(1);
    TEST_ASSERT_EQUAL_INT(7, p.ch[0].sample);
    run(2);
    TEST_ASSERT_FALSE(paula_busy(&p));
    paula_write(&p, 0x6, 400);
    paula_dma(&p, 0, true);
    run_to_next_line();
    TEST_ASSERT_EQUAL_INT(0, p.ch[0].sample);

    /* off and on within a word: from the beginning as well */
    run(5 * 400 + 10);
    TEST_ASSERT_EQUAL_INT(5, p.ch[0].sample);
    paula_dma(&p, 0, false);
    paula_dma(&p, 0, true);
    run_to_next_line();
    TEST_ASSERT_EQUAL_INT(0, p.ch[0].sample);
    run(400);
    TEST_ASSERT_EQUAL_INT(1, p.ch[0].sample);
}

static void test_shortest_dma_period(void)
{
    registers(0, 0x3000, 1000, 2, 0);
    paula_dma(&p, 0, true);
    run_to_next_line();
    intreq = 0;
    run(227 * 999 - 1);
    TEST_ASSERT_EQUAL_HEX16(0, intreq);
    run(1);
    TEST_ASSERT_EQUAL_HEX16(0x80, intreq);
}

static void test_manual_mode(void)
{
    registers(2, 0, 0, 300, 64);
    paula_write(&p, 0x2a, 0x0a14);
    TEST_ASSERT_EQUAL_INT(10, p.ch[2].sample);
    TEST_ASSERT_EQUAL_HEX16(0x200, intreq);
    intreq = 0;
    run(300);
    TEST_ASSERT_EQUAL_INT(20, p.ch[2].sample);
    paula_write(&p, 0x2a, 0x1e28);
    run(300);
    TEST_ASSERT_EQUAL_INT(30, p.ch[2].sample);
}

static void test_attached(void)
{
    /* channel 0 sets channel 1's volume and period in turn */
    chip[0x3001] = 32;
    chip[0x3002] = 1;                       /* period $100 */
    chip[0x3005] = 16;
    chip[0x3006] = 2;                       /* period $200 */
    paula_adkcon(&p, 0x11);
    registers(1, SQUARE, 16, 400, 64);
    registers(0, 0x3000, 4, 1000, 64);
    paula_dma(&p, 1, true);
    paula_dma(&p, 0, true);
    run_to_next_line();
    TEST_ASSERT_EQUAL_INT(32, p.ch[1].vol);
    TEST_ASSERT_EQUAL_INT(400, p.ch[1].per);
    run(1000);
    TEST_ASSERT_EQUAL_INT(0x100, p.ch[1].per);
    run(1000);
    TEST_ASSERT_EQUAL_INT(16, p.ch[1].vol);
    TEST_ASSERT_EQUAL_INT(0x100, p.ch[1].per);
    run(1000);
    TEST_ASSERT_EQUAL_INT(0x200, p.ch[1].per);
    TEST_ASSERT_EQUAL_INT(0, p.ch[0].level);
}

static void test_addresses_stay_in_chip_memory(void)
{
    chip[CHIP - 2] = 5;
    chip[CHIP - 1] = 6;
    chip[0] = 7;
    registers(0, 0xfffffffe, 0, 200, 64);
    paula_dma(&p, 0, true);
    run_to_next_line();
    TEST_ASSERT_EQUAL_INT(5, p.ch[0].sample);
    run(400);
    TEST_ASSERT_EQUAL_INT(7, p.ch[0].sample);
    run(65536ull * 2 * 200);
    TEST_ASSERT_TRUE(paula_busy(&p));
}

static void test_device_plays_its_cycles(void)
{
    paula_play(&p, 0, SQUARE, 32, 3, 400, 64);
    run(3 * 32 * 400 - 1);
    TEST_ASSERT_TRUE(paula_busy(&p));
    run(1);
    TEST_ASSERT_FALSE(paula_busy(&p));
    TEST_ASSERT_EQUAL_HEX16(0, intreq);     /* the device's own requests */

    paula_play(&p, 0, SQUARE, 32, 0, 400, 64);
    run_seconds(20);
    TEST_ASSERT_TRUE(paula_busy(&p));
    paula_stop(&p, 0, false);
    TEST_ASSERT_FALSE(paula_busy(&p));

    paula_play(&p, 0, 0, 131072, 1, 124, 64);
    run(131072ull * 124 - 1);
    TEST_ASSERT_TRUE(paula_busy(&p));
    run(1);
    TEST_ASSERT_FALSE(paula_busy(&p));
}

static void test_device_writes_follow_without_a_gap(void)
{
    paula_play(&p, 0, SQUARE, 32, 2, 400, 64);
    paula_play(&p, 0, SQUARE, 32, 0, 200, 32);
    paula_play(&p, 1, SINE, 32, 0, 300, 64);
    run(2 * 32 * 400 - 1);
    TEST_ASSERT_EQUAL_INT(-100 * 64, p.ch[0].level);
    run(1);
    TEST_ASSERT_EQUAL_INT(100 * 32, p.ch[0].level);
    paula_stop(&p, 0, false);
    TEST_ASSERT_TRUE(paula_busy(&p));       /* channel 1 */
    paula_play(&p, 0, SQUARE, 32, 1, 400, 64);
    paula_play(&p, 0, SQUARE, 32, 0, 200, 32);
    paula_stop(&p, 0, true);
    run(32 * 400);
    TEST_ASSERT_EQUAL_INT(AUD_IDLE, p.ch[0].state);
}

static uint32_t progress(int ch, bool *playing)
{
    return paula_progress(&p, ch, playing);
}

static void test_device_tells_what_has_ended(void)
{
    bool playing;

    paula_play(&p, 0, SQUARE, 32, 3, 200, 64);      /* a cycle: 6400 clocks */
    paula_play(&p, 0, SQUARE, 32, 1, 200, 64);
    TEST_ASSERT_TRUE(paula_stop(&p, 0, true));      /* the second one goes */
    paula_play(&p, 0, SQUARE, 32, 2, 200, 64);
    run(6399);
    TEST_ASSERT_EQUAL_UINT32(0, progress(0, &playing));
    TEST_ASSERT_TRUE(playing);
    run(6401 + 6400);
    /* the write that waits may play by now: it must not be dropped unseen */
    TEST_ASSERT_FALSE(paula_stop(&p, 0, true));
    TEST_ASSERT_EQUAL_UINT32(3, progress(0, &playing));
    TEST_ASSERT_TRUE(playing);
    run(100000);
    TEST_ASSERT_EQUAL_UINT32(2, progress(0, &playing));
    TEST_ASSERT_FALSE(playing);

    /* cycles of a write that plays on are no obstacle: one without an end
     * and with a short buffer has always ended some */
    paula_play(&p, 0, SQUARE, 2, 0, 113, 64);
    paula_play(&p, 0, SQUARE, 32, 1, 200, 64);
    run(100000);
    TEST_ASSERT_TRUE(paula_stop(&p, 0, true));
    TEST_ASSERT_TRUE(progress(0, &playing) > 0);
    TEST_ASSERT_TRUE(playing);
    paula_stop(&p, 0, false);

    /* a stop also forgets what was not asked for */
    paula_play(&p, 0, SQUARE, 32, 1, 200, 64);
    run(100000);
    paula_stop(&p, 0, false);
    paula_play(&p, 0, SQUARE, 32, 1, 200, 64);
    TEST_ASSERT_EQUAL_UINT32(0, progress(0, &playing));
    TEST_ASSERT_TRUE(playing);
}

static void test_device_drops_no_write(void)
{
    bool playing;

    /* one plays, PAULA_QUEUE wait, the next is refused */
    for (int i = 0; i <= PAULA_QUEUE; i++)
        TEST_ASSERT_TRUE(paula_play(&p, 0, SQUARE, 2, 1, 200, 64));
    TEST_ASSERT_FALSE(paula_play(&p, 0, SQUARE, 2, 1, 200, 64));
    run(400 * 10);
    TEST_ASSERT_EQUAL_UINT32(10, progress(0, &playing));
    TEST_ASSERT_TRUE(paula_play(&p, 0, SQUARE, 2, 1, 200, 64));
    run(400 * 100);
    TEST_ASSERT_EQUAL_UINT32(PAULA_QUEUE + 2 - 10, progress(0, &playing));
    TEST_ASSERT_FALSE(playing);
}

/* paula_skip() leaves everything as paula_run() does, but the mix */
static void test_skip(void)
{
    static paula_t q;
    static uint16_t q_intreq;

    for (int kind = 0; kind < 6; kind++) {
        setUp();
        paula_play(&p, 0, SQUARE, 32, 900, 200, 64);
        paula_play(&p, 0, SINE, 6, 7, 100, 20);
        paula_play(&p, 0, SQUARE, 32, kind & 1 ? 0 : 60000, 0, 40);
        registers(1, SQUARE, 16, 124, 64);
        paula_dma(&p, 1, true);
        registers(1, SINE, 7, 124, 50);     /* taken after a round */
        registers(2, SINE, 0, 100, 64);     /* 65536 words */
        paula_dma(&p, 2, true);
        registers(3, SINE, 16, 300, 64);
        paula_dma(&p, 3, true);
        run(5000);
        paula_dma(&p, 3, false);
        if (kind >= 4)
            paula_adkcon(&p, 0x02);         /* 1 changes 2's volume */
        intreq = 0;
        q = p;
        q_intreq = 0;
        q.intreq = &q_intreq;
        now += kind < 2 ? 7777777 : 77777777;
        q.sink = NULL;
        paula_run(&q, now);
        paula_skip(&p, now);
        TEST_ASSERT_EQUAL_HEX16(q_intreq, intreq);
        TEST_ASSERT_TRUE(q.now == p.now);
        TEST_ASSERT_TRUE(p.sink == sink);
        for (int i = 0; i < PAULA_CHANNELS; i++) {
            char what[32];
            snprintf(what, sizeof(what), "kind %d channel %d", kind, i);
            /* a write without an end counts to a limit only */
            if (p.ch[i].cycles == 0)
                q.ch[i].ended = p.ch[i].ended;
            TEST_ASSERT_EQUAL_MEMORY_MESSAGE(&q.ch[i], &p.ch[i], sizeof(p.ch[i]), what);
        }
        /* the mix goes on at the level of now */
        TEST_ASSERT_EQUAL_INT32((p.ch[1].level + p.ch[2].level) * 32768, p.acc[1]);
    }
}

static void opens(void)
{
    paula_set_sink(&p, sink);
}

/* The first sound falls into what is skipped: what follows is heard. */
static void test_output_opens_after_a_skip(void)
{
    paula_set_sink(&p, NULL);
    p.sound_starts = opens;
    paula_play(&p, 0, SILENCE, 32, 1, 200, 64);
    paula_play(&p, 0, SQUARE, 32, 0, 200, 64);
    TEST_ASSERT_NULL(p.sink);
    paula_skip(&p, 1000000);
    now = 1000000;
    run(100000);
    TEST_ASSERT_TRUE(frames > 0);
}

static void test_a_day_is_skipped_at_once(void)
{
    bool playing;
    clock_t t = clock();

    paula_play(&p, 0, SQUARE, 32, 0, 124, 64);
    registers(1, SQUARE, 1, 124, 64);
    paula_dma(&p, 1, true);
    paula_skip(&p, 86400ull * PAULA_HZ);
    TEST_ASSERT_TRUE(clock() - t < CLOCKS_PER_SEC / 2);
    TEST_ASSERT_TRUE(progress(0, &playing) <= 0xffff);
    TEST_ASSERT_TRUE(playing);
    TEST_ASSERT_EQUAL_INT(0, frames);
}

static void test_led_filter(void)
{
    static const struct { double hz, db; } ref[] = {    /* 3.1's output */
        { 400, 0 }, { 1200, -0.6 }, { 2000, -1.8 }, { 3000, -3.8 },
        { 5000, -8.4 }, { 8000, -15.4 },
    };
    double v[2];

    for (int i = 0; i < 6; i++) {
        for (int on = 0; on < 2; on++) {
            setUp();
            p.filter = on;
            registers(0, SINE, 1, 200, 64);
            /* two samples: a square wave of the wanted frequency */
            chip[SINE] = 100;
            chip[SINE + 1] = (uint8_t)-100;
            paula_write(&p, 0x6, (uint16_t)lrint(PAULA_HZ / 2 / ref[i].hz));
            paula_dma(&p, 0, true);
            run_seconds(1);
            v[on] = tone(0, (double)PAULA_HZ / 2 / lrint(PAULA_HZ / 2 / ref[i].hz), 1000, 40000);
        }
        TEST_ASSERT_FLOAT_WITHIN(0.3, ref[i].db, 20 * log10(v[1] / v[0]));
    }
}

/* A sine of 32 samples has images around multiples of its sample rate:
 * those above 24 kHz must not fold back. */
static void test_no_aliases(void)
{
    double hz = (double)PAULA_HZ / 32 / 124, sr = (double)PAULA_HZ / 124, base;

    registers(0, SINE, 16, 124, 64);
    paula_dma(&p, 0, true);
    run_seconds(1);
    base = tone(0, hz, 1000, 40000);
    TEST_ASSERT_TRUE(base > 9000);
    for (int k = 1; k <= 8; k++)
        for (int s = -1; s <= 1; s += 2) {
            double f = fmod(k * sr + s * hz, RATE), a;
            if (f > RATE / 2)
                f = RATE - f;
            if (k == 1 || fabs(f - hz) < 50)
                continue;
            a = tone(0, f, 1000, 40000);
            TEST_ASSERT_TRUE_MESSAGE(a < base * 0.001, "an alias above -60 dB");
        }
}

static void test_the_loudest_sound(void)
{
    double hz = (double)PAULA_HZ / 32 / 300;

    for (int i = 0; i < 32; i++)
        chip[SQUARE + i] = i < 16 ? 0x80 : 0x7f;
    registers(0, SQUARE, 16, 300, 64);
    registers(3, SQUARE, 16, 300, 64);
    paula_dma(&p, 0, true);
    paula_dma(&p, 3, true);
    run_seconds(1);
    /* 0.89 of full scale; the overshoot at the edges is cut, not wrapped */
    TEST_ASSERT_FLOAT_WITHIN(400, 0.89 * 32768 * 4 / M_PI, tone(0, hz, 1000, 40000));
    paula_write(&p, 0x08, 0);
    paula_write(&p, 0x38, 0);
    run_seconds(0.1);
    TEST_ASSERT_EQUAL_INT(0, out[2 * (frames - 1)]);    /* exactly */
}

/* ------------------------------------------------------------------ */

static void put(int n, int16_t v)
{
    int16_t f[2] = { v, (int16_t)-v };

    while (n--)
        sound_buffer_put(f, 1);
}

static void test_buffer(void)
{
    int16_t f[512 * 2];
    int step = 0, last = 0;

    sound_buffer_reset();
    put(SOUND_TARGET, 1000);
    sound_buffer_get(f, 512);               /* not enough yet: silence */
    TEST_ASSERT_EQUAL_INT(0, f[1022]);
    put(512, 1000);
    sound_buffer_get(f, 512);
    TEST_ASSERT_EQUAL_INT(1000, f[1022]);
    TEST_ASSERT_EQUAL_INT(-1000, f[1023]);

    /* runs dry, then all that was missed comes at once: a fade, no jump */
    last = 1000;
    for (int i = 0; i < 40; i++) {
        if (i == 10)
            put(10000, -1000);
        else if (i > 10)
            put(512, -1000);
        sound_buffer_get(f, 512);
        for (int k = 0; k < 512; k++) {
            int d = abs(f[2 * k] - last);
            step = d > step ? d : step;
            last = f[2 * k];
        }
        if (i == 9)
            TEST_ASSERT_EQUAL_INT(0, last);
    }
    TEST_ASSERT_EQUAL_INT(-1000, last);
    TEST_ASSERT_TRUE(step <= 5);
    /* and the sound is not late afterwards */
    TEST_ASSERT_INT_WITHIN(SOUND_TARGET / 4, SOUND_TARGET, sound_buffer_level());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_pitch);
    RUN_TEST(test_each_channel_has_its_side);
    RUN_TEST(test_separation);
    RUN_TEST(test_volume);
    RUN_TEST(test_registers_are_taken_when_the_last_word_begins);
    RUN_TEST(test_a_new_period_counts_from_the_next_sample);
    RUN_TEST(test_dma_off_holds_the_last_sample);
    RUN_TEST(test_one_more_request_after_dma_off);
    RUN_TEST(test_dma_starts_with_the_next_line);
    RUN_TEST(test_next_request_is_foretold);
    RUN_TEST(test_restart);
    RUN_TEST(test_shortest_dma_period);
    RUN_TEST(test_manual_mode);
    RUN_TEST(test_attached);
    RUN_TEST(test_addresses_stay_in_chip_memory);
    RUN_TEST(test_device_plays_its_cycles);
    RUN_TEST(test_device_writes_follow_without_a_gap);
    RUN_TEST(test_device_tells_what_has_ended);
    RUN_TEST(test_device_drops_no_write);
    RUN_TEST(test_skip);
    RUN_TEST(test_output_opens_after_a_skip);
    RUN_TEST(test_a_day_is_skipped_at_once);
    RUN_TEST(test_led_filter);
    RUN_TEST(test_no_aliases);
    RUN_TEST(test_the_loudest_sound);
    RUN_TEST(test_buffer);
    return UNITY_END();
}
