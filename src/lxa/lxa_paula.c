/*
 * lxa_paula.c - Paula's four audio channels and their stereo mix
 * (Phase 279).
 *
 * A channel plays words of two samples, each for AUDxPER colour clocks
 * (Hardware Reference Manual, Audio Hardware).  With DMA it reads AUDxLEN
 * words from AUDxLC.  When the last of them begins it takes both registers
 * again for the next round and requests its interrupt; it does the same when
 * DMA is switched on, which always starts at the beginning (probe
 * exec/audiocut).  Without DMA it is in manual mode: at the end of a word it
 * plays AUDxDAT again and requests an interrupt, unless the last request
 * still waits - then it ends, and the last sample stays on the output.  A
 * new period counts from the next sample, a new volume at once.
 *
 * The output of a channel is a staircase.  Each step is added to the mix as
 * a band limited step at its exact time, so nothing above half the output
 * rate folds back.  Then follows the low pass that the power LED switches
 * (CIA-A port A); after boot it is on.
 *
 * This file knows nothing of the emulator or the host: lxa_sound.c gives it
 * the time and takes the mix.
 */

#include <math.h>
#include <string.h>

#include "lxa_paula.h"

#define ADKCON_VOL(ch)  (0x01u << (ch))     /* attached to the next channel's volume */
#define ADKCON_PER(ch)  (0x10u << (ch))     /* ... and period */

/* DMA brings a channel one word per raster line (probe exec/audioloop) */
#define LINE_CLOCKS     227u

#define PHASES          256
#define KERNEL_BITS     15
/* full scale of a side (two channels at volume 64) is 0.89 of the output's:
 * FS-UAE's loudness, and room for the overshoot of band limited steps */
#define GAIN            1837                /* / 1024 */

/* The LED filter: two poles, fitted to what the reference machine's output
 * lacks: 1.8 dB at 2 kHz, 8.4 at 5 kHz, 19.6 at 10 kHz (within 0.3 dB). */
#define FILTER_HZ       3931.0
#define FILTER_Q        0.512

static int16_t s_kernel[PHASES][PAULA_TAPS];
static double  s_b, s_a1, s_a2;             /* (b, 2b, b) / (1, a1, a2) */

/* a sinc with its -6 dB point at 0.45 of the rate, in a Blackman window;
 * each phase sums up to exactly one, so that no step leaves an offset */
static void make_kernel(void)
{
    for (int ph = 0; ph < PHASES; ph++) {
        double v[PAULA_TAPS], sum = 0;
        int rest = 1 << KERNEL_BITS;

        for (int i = 0; i < PAULA_TAPS; i++) {
            double x = i - (PAULA_TAPS / 2 - 1) - (double)ph / PHASES;
            double w = (x + PAULA_TAPS / 2) / PAULA_TAPS;
            double a = M_PI * 0.9 * x;

            v[i] = (x == 0 ? 1 : sin(a) / a)
                 * (0.42 - 0.5 * cos(2 * M_PI * w) + 0.08 * cos(4 * M_PI * w));
            sum += v[i];
        }
        for (int i = 0; i < PAULA_TAPS; i++) {
            s_kernel[ph][i] = (int16_t)lrint(v[i] / sum * (1 << KERNEL_BITS));
            rest -= s_kernel[ph][i];
        }
        s_kernel[ph][PAULA_TAPS / 2 - 1] += (int16_t)rest;
    }
}

static void make_filter(void)
{
    double w = 2 * M_PI * FILTER_HZ / PAULA_RATE;
    double alpha = sin(w) / (2 * FILTER_Q), a0 = 1 + alpha;

    s_b = (1 - cos(w)) / 2 / a0;
    s_a1 = -2 * cos(w) / a0;
    s_a2 = (1 - alpha) / a0;
}

void paula_init(paula_t *p, const uint8_t *chip, uint32_t chip_size, uint16_t *intreq)
{
    memset(p, 0, sizeof(*p));
    p->chip = chip;
    p->chip_mask = chip_size - 1;
    p->intreq = intreq;
    p->separation = 100;
    p->filter = true;
    paula_set_rate(p, PAULA_RATE);
    if (!s_kernel[0][PAULA_TAPS / 2 - 1]) {
        make_kernel();
        make_filter();
    }
}

void paula_set_sink(paula_t *p, paula_sink_t sink)
{
    p->sink = sink;
}

void paula_set_rate(paula_t *p, double frames_per_second)
{
    p->step = (uint64_t)(frames_per_second / PAULA_HZ * 4294967296.0);
}

bool paula_busy(const paula_t *p)
{
    for (int i = 0; i < PAULA_CHANNELS; i++)
        if (p->ch[i].state != AUD_IDLE)
            return true;
    return false;
}

/* ------------------------------------------------------------------ */
/* the mix                                                            */
/* ------------------------------------------------------------------ */

void paula_flush(paula_t *p)
{
    if (p->fill && p->sink)
        p->sink(p->block, p->fill);
    p->fill = 0;
}

static int16_t clip(double v)
{
    return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)lrint(v);
}

/* it also runs while it is switched off, so that switching does not click */
static double led_filter(double d[2], double in)
{
    double out = s_b * in + d[0];

    d[0] = 2 * s_b * in - s_a1 * out + d[1];
    d[1] = s_b * in - s_a2 * out;
    return out;
}

static void put_frame(paula_t *p)
{
    double side[2], other = (100 - p->separation) / 200.0;

    for (int s = 0; s < 2; s++) {
        p->acc[s] += p->ring[s][p->pos];
        p->ring[s][p->pos] = 0;
        double v = (double)p->acc[s] * GAIN / (1 << (KERNEL_BITS + 10));
        double low = led_filter(p->delay[s], v);
        side[s] = p->filter ? low : v;
    }
    p->pos = (p->pos + 1) % PAULA_TAPS;
    p->block[2 * p->fill] = clip(side[0] + (side[1] - side[0]) * other);
    p->block[2 * p->fill + 1] = clip(side[1] + (side[0] - side[1]) * other);
    if (++p->fill == PAULA_BLOCK)
        paula_flush(p);
}

static void mix_until(paula_t *p, uint64_t t)
{
    if (p->sink) {
        while (p->now < t) {
            /* in parts: the product must fit */
            uint64_t n = t - p->now > PAULA_HZ ? PAULA_HZ : t - p->now;

            p->frac += n * p->step;
            p->now += n;
            for (; p->frac >> 32; p->frac -= 1ull << 32)
                put_frame(p);
        }
    }
    p->now = t;
}

/* the channel's output changes now */
static void set_level(paula_t *p, int i)
{
    paula_channel_t *c = &p->ch[i];
    bool attached = (p->adkcon & (ADKCON_VOL(i) | ADKCON_PER(i))) != 0;
    int level = attached ? 0 : c->sample * c->vol;
    int d = level - c->level;
    int side = i == 1 || i == 2;
    const int16_t *k;

    if (!d)
        return;
    if (p->sound_starts) {
        void (*starts)(void) = p->sound_starts;
        p->sound_starts = NULL;
        starts();
    }
    c->level = level;
    if (!p->sink)
        return;
    k = s_kernel[p->frac >> 24];
    for (int j = 0; j < PAULA_TAPS; j++)
        p->ring[side][(p->pos + (unsigned)j) % PAULA_TAPS] += d * k[j];
}

/* ------------------------------------------------------------------ */
/* the channels                                                       */
/* ------------------------------------------------------------------ */

static uint16_t request_bit(int i)
{
    return (uint16_t)(0x0080u << i);
}

static void request(paula_t *p, int i)
{
    /* audio.device's handler takes its own requests at once */
    if (!p->ch[i].device)
        *p->intreq |= request_bit(i);
}

static void take_registers(paula_channel_t *c)
{
    c->ptr = c->lc;
    c->words = c->len ? c->len : 65536u;
}

static void set_registers(paula_channel_t *c, const paula_play_t *w)
{
    c->lc = w->lc;
    c->len = w->len;
    c->per = w->per;
    c->vol = w->vol;
    c->cycles = w->cycles;
}

/* A write without an end may repeat for days before anybody asks. */
static void count_cycles(paula_channel_t *c, uint64_t n)
{
    if (c->cycles || c->ended + n < 0xffff)
        c->ended += (uint32_t)n;
}

/* audio.device's write has been played once more: false if that was all */
static bool next_cycle(paula_t *p, int i)
{
    paula_channel_t *c = &p->ch[i];

    count_cycles(c, 1);
    if (c->cycles && --c->cycles == 0) {
        c->write_ended = true;
        if (!c->queued) {
            c->dma = c->device = false;
            return false;
        }
        set_registers(c, &c->queue[c->first]);
        c->first = (c->first + 1) % PAULA_QUEUE;
        c->queued--;
    }
    take_registers(c);
    return true;
}

/* the next word into AUDxDAT: false if the channel ends */
static bool next_word(paula_t *p, int i)
{
    paula_channel_t *c = &p->ch[i];

    if (!c->dma) {
        if (*p->intreq & request_bit(i))
            return false;
        request(p, i);
        return true;
    }
    if (!c->words && !next_cycle(p, i))
        return false;
    c->dat = (uint16_t)(p->chip[c->ptr & p->chip_mask] << 8
                        | p->chip[(c->ptr + 1) & p->chip_mask]);
    c->ptr += 2;
    if (--c->words == 0 && !c->device) {
        take_registers(c);
        request(p, i);
    }
    return true;
}

static void play_byte(paula_t *p, int i, uint8_t byte)
{
    paula_channel_t *c = &p->ch[i];
    uint32_t per = c->per ? c->per : 65536u;

    if (c->dma && per * 2 < LINE_CLOCKS)
        per = LINE_CLOCKS / 2 + (c->state == AUD_LOW);
    c->next = p->now + per;
    c->sample = (int8_t)byte;
    set_level(p, i);
}

uint64_t paula_next_request(const paula_t *p, int i)
{
    const paula_channel_t *c = &p->ch[i];
    uint64_t word = 2 * (uint64_t)(c->per ? c->per : 65536u);

    if (c->state == AUD_IDLE || c->device)
        return UINT64_MAX;
    if (c->state == AUD_START)
        return c->next;
    if (p->adkcon & (ADKCON_VOL(i) | ADKCON_PER(i)))
        return c->next;
    if (c->dma && word < LINE_CLOCKS)
        word = LINE_CLOCKS;
    /* the request comes with the buffer's last word, or at the next one's
     * turn when the DMA is off */
    return c->next + (c->state == AUD_HIGH ? (word + 1) / 2 : 0)
           + (c->dma ? (c->words - 1) * word : 0);
}

/* The end of a byte.  A channel attached to the next one plays nothing: its
 * words are the other's volumes (at the first byte) or periods (at the
 * second), or both in turn. */
static void next_byte(paula_t *p, int i)
{
    paula_channel_t *c = &p->ch[i];
    paula_channel_t *other = i + 1 < PAULA_CHANNELS ? &p->ch[i + 1] : NULL;
    bool vol = (p->adkcon & ADKCON_VOL(i)) != 0;
    bool per = (p->adkcon & ADKCON_PER(i)) != 0;

    if (c->state == AUD_START) {
        if (!c->dma) {
            c->state = AUD_IDLE;
            return;
        }
        request(p, i);
    }
    if (c->state == AUD_HIGH) {
        if (per) {
            if (!next_word(p, i)) {
                c->state = AUD_IDLE;
                return;
            }
            if (other)
                other->per = c->dat;
        }
        c->state = AUD_LOW;
        play_byte(p, i, (uint8_t)c->dat);
        return;
    }
    if ((vol || !per) && !next_word(p, i)) {
        c->state = AUD_IDLE;
        return;
    }
    if (vol && other) {
        other->vol = (c->dat & 0x40) ? 64 : c->dat & 0x3f;
        set_level(p, i + 1);
    }
    c->state = AUD_HIGH;
    play_byte(p, i, (uint8_t)(c->dat >> 8));
}

void paula_run(paula_t *p, uint64_t now)
{
    for (;;) {
        int first = -1;

        for (int i = 0; i < PAULA_CHANNELS; i++)
            if (p->ch[i].state != AUD_IDLE && p->ch[i].next <= now
                && (first < 0 || p->ch[i].next < p->ch[first].next))
                first = i;
        if (first < 0)
            break;
        mix_until(p, p->ch[first].next);
        next_byte(p, first);
    }
    if (now > p->now)
        mix_until(p, now);
}

/* Leaps over whole rounds of a buffer that repeats, up to time t. */
static void leap(paula_t *p, int i, uint64_t t)
{
    paula_channel_t *c = &p->ch[i];
    uint32_t words = c->len ? c->len : 65536u;
    uint32_t per = c->per ? c->per : 65536u;
    uint64_t round = words * (uint64_t)(per * 2 < LINE_CLOCKS ? LINE_CLOCKS : per * 2);
    uint64_t n;

    /* only if the next round is the same: the registers have not changed */
    if (!c->dma || (p->adkcon & 0xff) || c->ptr + 2 * c->words != c->lc + 2 * words)
        return;
    n = (t - c->next) / round;
    if (c->device && c->cycles && n > c->cycles - 1)
        n = c->cycles - 1;
    if (!n)
        return;
    c->next += n * round;
    if (c->device) {
        count_cycles(c, n);
        if (c->cycles)
            c->cycles -= (uint32_t)n;
    } else {
        request(p, i);
    }
}

void paula_skip(paula_t *p, uint64_t now)
{
    paula_sink_t sink = p->sink;
    void (*starts)(void) = p->sound_starts;
    uint64_t t;

    /* the output opens at the first sound that is mixed, not in here */
    p->sink = NULL;
    p->sound_starts = NULL;
    if (p->adkcon & 0xff) {     /* the channels depend on each other */
        paula_run(p, now);
    } else {
        for (int i = 0; i < PAULA_CHANNELS; i++) {
            paula_channel_t *c = &p->ch[i];

            while (c->state != AUD_IDLE && c->next <= now) {
                leap(p, i, now);
                t = p->now;
                p->now = c->next;
                next_byte(p, i);
                p->now = t;
            }
        }
        p->now = now > p->now ? now : p->now;
    }
    p->sink = sink;
    p->sound_starts = starts;
    /* the mix goes on with the levels of now */
    memset(p->ring, 0, sizeof(p->ring));
    p->acc[0] = (p->ch[0].level + p->ch[3].level) * (1 << KERNEL_BITS);
    p->acc[1] = (p->ch[1].level + p->ch[2].level) * (1 << KERNEL_BITS);
}

/* ------------------------------------------------------------------ */
/* what programs do                                                   */
/* ------------------------------------------------------------------ */


void paula_dma(paula_t *p, int i, bool on)
{
    paula_channel_t *c = &p->ch[i];

    if (c->device)              /* the program takes the channel over */
        paula_stop(p, i, false);
    c->dma = on;
    if (!on)
        return;
    /* the first word comes with the next raster line, and the request with
     * it: a program may still set the period (probe exec/audiohandler) */
    take_registers(c);
    c->state = AUD_START;
    c->next = (p->now / LINE_CLOCKS + 1) * LINE_CLOCKS;
}

void paula_write(paula_t *p, unsigned reg, uint16_t value)
{
    int i = (int)(reg >> 4) & 3;
    paula_channel_t *c = &p->ch[i];

    switch (reg & 0xe) {
        case 0x0:
            c->lc = (c->lc & 0xffffu) | (uint32_t)value << 16;
            break;
        case 0x2:
            c->lc = (c->lc & 0xffff0000u) | (value & 0xfffeu);
            break;
        case 0x4:
            c->len = value;
            break;
        case 0x6:
            c->per = value;
            break;
        case 0x8:
            c->vol = (value & 0x40) ? 64 : value & 0x3f;
            set_level(p, i);
            break;
        case 0xa:
            if (c->dma)
                break;          /* DMA writes the register itself */
            c->dat = value;
            if (c->state == AUD_IDLE && !(*p->intreq & request_bit(i))) {
                c->state = AUD_LOW;
                next_byte(p, i);
            }
            break;
    }
}

void paula_adkcon(paula_t *p, uint16_t adkcon)
{
    p->adkcon = adkcon & 0xff;
    for (int i = 0; i < PAULA_CHANNELS; i++)
        set_level(p, i);
}

bool paula_play(paula_t *p, int i, uint32_t lc, uint32_t bytes, uint32_t cycles,
                uint16_t per, uint16_t vol)
{
    paula_channel_t *c = &p->ch[i];
    paula_play_t w = {
        .lc = lc,
        .cycles = cycles,
        .len = (uint16_t)(bytes >> 1),          /* probe exec/audioedge */
        .per = per,
        .vol = vol > 64 ? 64 : (uint8_t)vol,
    };

    if (c->device) {
        if (c->queued == PAULA_QUEUE)
            return false;
        c->queue[(c->first + c->queued++) % PAULA_QUEUE] = w;
        return true;
    }
    set_registers(c, &w);
    c->device = c->dma = true;
    take_registers(c);
    c->state = AUD_LOW;
    next_byte(p, i);
    return true;
}

bool paula_stop(paula_t *p, int i, bool queued_only)
{
    paula_channel_t *c = &p->ch[i];

    if (queued_only && c->write_ended)
        return false;
    c->queued = 0;
    if (queued_only)
        return true;
    c->ended = 0;
    c->write_ended = false;
    if (!c->device)
        return true;
    c->dma = c->device = false;
    c->cycles = 0;
    c->state = AUD_IDLE;        /* the last sample stays */
    return true;
}

uint32_t paula_progress(paula_t *p, int i, bool *playing)
{
    uint32_t n = p->ch[i].ended;

    p->ch[i].ended = 0;
    p->ch[i].write_ended = false;
    *playing = p->ch[i].device;
    return n;
}
