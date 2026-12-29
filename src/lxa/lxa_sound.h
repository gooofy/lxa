/*
 * lxa_sound.h - Paula's sound on the host (Phase 279).  See lxa_sound.c.
 */

#ifndef LXA_SOUND_H
#define LXA_SOUND_H

#include <stdbool.h>
#include <stdint.h>

/* closes the output; the next use starts anew */
void sound_shutdown(void);

/* brings the channels, INTREQ's audio bits and the output up to date */
void sound_poll(void);

/* a channel plays, and its end may be waited for */
bool sound_busy(void);

/* when one of the channels (bits as in INTREQ) asks for an interrupt: the
 * virtual clock's cycle, or how many microseconds from now on the host's */
uint64_t sound_request_cycle(uint16_t channels);
uint64_t sound_request_us(uint16_t channels);

/* the program writes a register: AUDxLCH..AUDxDAT, ADKCON, DMACON */
void sound_audio_register(uint16_t reg, uint16_t value);
void sound_adkcon(uint16_t adkcon);
void sound_dmacon(uint16_t before, uint16_t now);
/* the power LED, which also switches the audio filter */
void sound_led(bool bright);

/* audio.device */
bool sound_play(int channel, uint32_t data, uint32_t length, uint32_t cycles,
                uint16_t period, uint16_t volume);
bool sound_stop(int channel, bool queued_only);
/* bits 1-31: cycles that have ended since the last call; bit 0: it plays on */
uint32_t sound_progress(int channel);

/* for tests: this takes the mix instead of a sound device, whose opening
 * takes open_ms; NULL ends it */
void sound_test_device(void (*sink)(const int16_t *frames, int n), unsigned open_ms);

/*
 * The buffer between the emulation, which mixes, and the host's sound
 * thread.  sound_buffer_get() also runs dry in good order: the last value
 * fades out, and the sound fades in when enough is there again.
 */
void sound_buffer_reset(void);
void sound_buffer_put(const int16_t *frames, int n);
void sound_buffer_get(int16_t *frames, int n);
/* what lies in it after a get(), averaged */
int  sound_buffer_level(void);

/* frames that should be left when the host has taken its part */
#define SOUND_TARGET    960         /* 20 ms */

#endif /* LXA_SOUND_H */
