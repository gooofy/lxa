/*
 * lxa_cia.h - CIA timers and the CPU's interrupt line (see lxa_cia.c)
 */

#ifndef LXA_CIA_H
#define LXA_CIA_H

#include <stdbool.h>
#include <stdint.h>

/* INTENA/INTREQ bits of the two CIAs */
#define INTREQ_PORTS    0x0008u         /* CIA-A, level 2 */
#define INTREQ_EXTER    0x2000u         /* CIA-B, level 6 */
/* ... and of Paula's audio channels, level 4 */
#define INTREQ_AUDIO    0x0780u

void cia_reset(void);

/* a timer or interrupt register at this address?  Anything else is left to
 * the caller (false) */
bool cia_read(uint32_t address, uint8_t *value);
bool cia_write(uint32_t address, uint8_t value);

/* Bring the timers up to date and set the interrupt line, at the start of a
 * slice, after sound_poll(). */
void cia_poll(void);

/* Set the CPU's interrupt line; INTENA or INTREQ changed. */
void irq_update(void);
/* the same after a change of what the audio channels ask for, or when */
void irq_audio_changed(void);

/* Wall clock: how long an idle host may sleep, at most `max` microseconds,
 * and to be called when it has slept. */
uint32_t cia_sleep_us(uint32_t max);
void cia_slept(void);

/* The VBlank interrupt (level 3) wants the CPU, or no longer does. */
void irq_vblank(bool on);
bool irq_vblank_waits(void);

/* Deterministic clock: `cycles`, or less when an enabled timer or audio
 * channel interrupts before. */
int  cia_limit_slice(int cycles);
/* Did the last slice end early for one of them?  (Asking resets it.) */
bool cia_slice_was_cut(void);

#endif /* LXA_CIA_H */
