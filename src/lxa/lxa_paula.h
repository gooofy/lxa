/*
 * lxa_paula.h - Paula's four audio channels and their stereo mix
 * (Phase 279).  See lxa_paula.c.
 *
 * All times are colour clocks (PAULA_HZ) and must not go backwards.
 */

#ifndef LXA_PAULA_H
#define LXA_PAULA_H

#include <stdbool.h>
#include <stdint.h>

#define PAULA_HZ        3546895u        /* PAL */
#define PAULA_CHANNELS  4
#define PAULA_RATE      48000           /* output frames per second */
#define PAULA_TAPS      32              /* of the band limiting filter */
#define PAULA_BLOCK     256             /* frames given to the sink at a time */

/* the mix: interleaved 16 bit frames, left and right */
typedef void (*paula_sink_t)(const int16_t *frames, int n);

typedef struct {
    uint32_t lc, cycles;
    uint16_t len, per;
    uint8_t  vol;
} paula_play_t;

typedef struct {
    /* the registers */
    uint32_t lc;
    uint16_t len, per, dat;
    uint8_t  vol;
    /* what the channel does */
    enum { AUD_IDLE, AUD_HIGH, AUD_LOW } state;     /* the byte being played */
    bool     dma;
    uint32_t ptr, words;        /* DMA: the next word, words left */
    uint64_t next;              /* the byte being played ends here */
    int      sample, level;     /* DAC input, sample * volume */
    /* audio.device's writes */
    bool     device;
    uint32_t cycles;            /* left, 0: until it is stopped */
    paula_play_t queue[2];      /* what follows */
    int      queued;
} paula_channel_t;

typedef struct {
    paula_channel_t ch[PAULA_CHANNELS];
    const uint8_t *chip;        /* chip memory */
    uint32_t  chip_mask;        /* its size - 1 */
    uint16_t *intreq;           /* INTREQ: the channels' request bits */
    uint16_t  adkcon;           /* the attach bits, 0-7 */
    uint64_t  now;
    /* called before the first level that is not silence; sets the sink */
    void    (*sound_starts)(void);
    /* the mix */
    paula_sink_t sink;          /* NULL: nothing is mixed */
    uint64_t  step;             /* output frames per clock, 32.32 */
    uint64_t  frac;             /* position in the output frame, 0.32 */
    int       separation;       /* of the stereo sides, percent */
    bool      filter;           /* the LED filter is on */
    double    delay[2][2];      /* ... its memory */
    int32_t   acc[2];
    int32_t   ring[2][PAULA_TAPS];
    unsigned  pos;
    int16_t   block[PAULA_BLOCK * 2];
    int       fill;
} paula_t;

void paula_init(paula_t *p, const uint8_t *chip, uint32_t chip_size, uint16_t *intreq);
/* where the mix goes; the rate differs from PAULA_RATE a little for a sink
 * with a clock of its own */
void paula_set_sink(paula_t *p, paula_sink_t sink);
void paula_set_rate(paula_t *p, double frames_per_second);

/* plays up to a time; everything below takes effect at that time */
void paula_run(paula_t *p, uint64_t now);
/* gives the sink what is mixed */
void paula_flush(paula_t *p);

/* a write to AUDxLCH..AUDxDAT: reg is the offset from $dff0a0 */
void paula_write(paula_t *p, unsigned reg, uint16_t value);
void paula_adkcon(paula_t *p, uint16_t adkcon);
/* a channel's DMA is switched on or off */
void paula_dma(paula_t *p, int ch, bool on);

/* audio.device: play `bytes` at lc `cycles` times (0: until paula_stop()),
 * right after the writes that still play */
void paula_play(paula_t *p, int ch, uint32_t lc, uint32_t bytes, uint32_t cycles,
                uint16_t per, uint16_t vol);
void paula_stop(paula_t *p, int ch, bool queued_only);

/* does any channel play? */
bool paula_busy(const paula_t *p);

#endif /* LXA_PAULA_H */
