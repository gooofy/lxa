/*
 * lxa_cia.c - the interval timers of the two CIAs and their interrupts
 * (Phase 279, probe exec/ciatimer).
 *
 * Programs start timers A and B by writing the registers and get their
 * interrupts through cia.resource (Aegis Sonix' sequencer, Fish GurusGuide).
 * A timer counts the E clock, or timer B the underflows of timer A; it
 * interrupts every latch + 1 counts.  CIA-A interrupts at level 2 (INTREQ
 * PORTS), CIA-B at level 6 (EXTER).
 *
 * Nothing runs in the background: the state is brought up to date whenever
 * a register is read or written, and the run loops end their slice where an
 * enabled timer interrupts next (cia_limit_slice()).
 *
 * Of the ports only the two outputs of CIA-A's port A are here: the power
 * LED, which switches the audio filter, and the ROM overlay, and one input,
 * the mouse's left button; the disk drive's read as inactive.  The keyboard's
 * serial data register is in lxa_custom.c.  CIA-A's time of day counts the
 * frames (probe exec/ciatod) and can only be read.  Everything else reads as $FF.
 */

#include "lxa_internal.h"
#include "lxa_vclock.h"
#include "lxa_cia.h"

#define ECLOCK_HZ       709379u         /* PAL */

#define CR_START        0x01u
#define CR_ONESHOT      0x08u
#define CR_LOAD         0x10u
#define CR_NO_ECLOCK    0x20u           /* timer A: counts CNT, not the E clock */
#define CRB_INMODE      0x60u
#define CRB_COUNTS_A    0x40u           /* $40 and $60: CNT is high, no device pulls it */

#define ICR_SETCLR      0x80u

typedef struct {
    uint16_t latch, count;
    uint8_t  cr;
    uint32_t owed;              /* interrupts the host slept through */
} cia_timer_t;

typedef struct {
    cia_timer_t t[2];           /* A, B */
    uint8_t     request, mask;  /* interrupt control register */
    uint64_t    now;            /* E clock ticks counted so far */
} cia_t;

static cia_t s_cia[2];          /* CIA-A, CIA-B */
static const uint16_t s_intreq_bit[2] = { INTREQ_PORTS, INTREQ_EXTER };
static uint8_t s_pra;            /* CIA-A port A, the outputs */
static uint32_t s_tod;           /* CIA-A's time of day as the reader sees it, */
static bool  s_tod_held;         /* the same from the high byte to the low one */
static bool  s_vblank;          /* the VBlank interrupt waits for the CPU */
static bool  s_slice_cut;

static uint64_t eclock_now(void)
{
    uint64_t c, hz;

    if (vclock_deterministic()) {
        c = vclock_cycles();
        hz = vclock_cpu_hz();
    } else {
        c = vclock_now_us();
        hz = 1000000u;
    }
    return c / hz * ECLOCK_HZ + c % hz * ECLOCK_HZ / hz;
}

/* count n pulses; returns the number of underflows */
static uint64_t timer_count(cia_timer_t *t, uint64_t n)
{
    uint64_t under, period = (uint64_t)t->latch + 1;

    if (!(t->cr & CR_START))
        return 0;
    if (n <= t->count) {
        t->count -= (uint16_t)n;
        return 0;
    }
    n -= (uint64_t)t->count + 1;
    if (t->cr & CR_ONESHOT) {
        t->cr &= (uint8_t)~CR_START;
        t->count = t->latch;
        return 1;
    }
    under = 1 + n / period;
    t->count = (uint16_t)(t->latch - n % period);
    return under;
}

static bool counts_a(const cia_timer_t *b)
{
    return (b->cr & CRB_COUNTS_A) != 0;
}

static void cut_slice(void)
{
    s_slice_cut = true;
    vclock_end_timeslice();
}

/* sets the CPU's interrupt line; is it a CIA's or an audio channel's? */
static unsigned irq_line(void)
{
    unsigned level = s_vblank ? 3 : 0;
    uint16_t wants;

    for (int i = 0; i < 2; i++)
        if (s_cia[i].request & s_cia[i].mask)
            g_intreq |= s_intreq_bit[i];
    wants = (g_intena & INTENA_MASTER)
          ? g_intena & g_intreq & (INTREQ_PORTS | INTREQ_AUDIO | INTREQ_EXTER) : 0;
    if (wants & INTREQ_EXTER)
        level = 6;
    else if (wants & INTREQ_AUDIO)
        level = 4;
    else if (wants && !level)
        level = 2;
    m68k_set_irq(level);
    return wants ? level : 0;
}

void irq_update(void)
{
    /* Musashi looks at the line when a slice starts and when SR changes.
     * (VBlank alone waits for one of them.) */
    if (irq_line() > ((m68k_get_reg(NULL, M68K_REG_SR) >> 8) & 7u))
        cut_slice();
}

/* Timer k has underflowed `under` times.  A CIA holds one request: further
 * underflows are lost unless the CPU would have taken each interrupt at once,
 * which it would while it only slept, let the interrupt through and had not
 * left one waiting.  An underflow at any other time means that the CPU is
 * late by itself, so what is still owed is lost then too. */
static void request(cia_t *c, int k, uint64_t under, bool slept)
{
    uint8_t bit = (uint8_t)(1u << k);
    uint16_t gate = INTENA_MASTER | s_intreq_bit[c - s_cia];

    if (!under)
        return;
    if (slept && (c->mask & ~c->request & bit) && (g_intena & gate) == gate)
        c->t[k].owed = (uint32_t)(under - 1);
    else
        c->t[k].owed = 0;
    c->request |= bit;
}

/* slept: the host slept because the emulated CPU had nothing to do, which on
 * an Amiga takes each interrupt then.  (Not after a longer stall.) */
static void cia_sync(cia_t *c, bool slept)
{
    uint64_t now, n, a;

    if (!((c->t[0].cr | c->t[1].cr) & CR_START))
        return;
    now = eclock_now();
    n = now > c->now ? now - c->now : 0;    /* the host's clock was set back */
    c->now = now;
    if (!n)
        return;
    slept = slept && n < ECLOCK_HZ / 50;
    a = c->t[0].cr & CR_NO_ECLOCK ? 0 : timer_count(&c->t[0], n);
    request(c, 0, a, slept);
    if (counts_a(&c->t[1]))
        n = a;
    else if (c->t[1].cr & CRB_INMODE)
        n = 0;
    request(c, 1, n ? timer_count(&c->t[1], n) : 0, slept);
}

/* the tick at which the CIA asks for an interrupt it has not asked for yet */
static uint64_t cia_next(const cia_t *c)
{
    const cia_timer_t *a = &c->t[0], *b = &c->t[1];
    uint8_t want = c->mask & (uint8_t)~c->request;
    uint64_t next = UINT64_MAX, t;
    bool a_runs = (a->cr & (CR_START | CR_NO_ECLOCK)) == CR_START;

    if (c->request & c->mask)
        return next;            /* the interrupt is on its way */
    if ((want & 1) && a_runs)
        next = c->now + a->count + 1;
    if ((want & 2) && (b->cr & CR_START)) {
        if (counts_a(b))
            t = !a_runs || ((a->cr & CR_ONESHOT) && b->count) ? UINT64_MAX
              : c->now + a->count + 1 + (uint64_t)b->count * ((uint64_t)a->latch + 1);
        else
            t = b->cr & CRB_INMODE ? UINT64_MAX : c->now + b->count + 1;
        if (t < next)
            next = t;
    }
    return next;
}

/* the audio channels whose next request interrupts */
static uint16_t audio_wanted(void)
{
    return g_intena & (uint16_t)~g_intreq & INTREQ_AUDIO;
}

/* the next interrupt as a cycle count of the virtual clock */
static uint64_t next_cycle(void)
{
    uint64_t next = UINT64_MAX, hz = vclock_cpu_hz(), sound = UINT64_MAX;

    if (audio_wanted())
        sound = sound_request_cycle(audio_wanted());

    for (int i = 0; i < 2; i++) {
        uint64_t t = cia_next(&s_cia[i]);
        if (t < next)
            next = t;
    }
    if (next == UINT64_MAX)
        return sound;
    next = next / ECLOCK_HZ * hz + (next % ECLOCK_HZ * hz + ECLOCK_HZ - 1) / ECLOCK_HZ;
    return next < sound ? next : sound;
}

/* the running slice was planned without the interrupt that comes next now */
static void slice_end_early(void)
{
    if (vclock_deterministic() && next_cycle() < vclock_slice_end())
        cut_slice();
}

void irq_audio_changed(void)
{
    irq_update();
    slice_end_early();
}

void cia_reset(void)
{
    memset(s_cia, 0, sizeof(s_cia));
    for (int i = 0; i < 2; i++)
        for (int k = 0; k < 2; k++)
            s_cia[i].t[k].latch = s_cia[i].t[k].count = 0xffff;
    s_pra = 0;                  /* LED bright (probe exec/ledfilter) */
    sound_led(true);
    s_tod_held = false;
    s_vblank = false;
    s_slice_cut = false;
    /* until the ROM has set up its handlers (liblxa may start again) */
    g_intena &= (uint16_t)~(INTREQ_PORTS | INTREQ_AUDIO | INTREQ_EXTER);
    g_intreq &= (uint16_t)~(INTREQ_PORTS | INTREQ_AUDIO | INTREQ_EXTER);
}

void cia_poll(void)
{
    cia_sync(&s_cia[0], false);
    cia_sync(&s_cia[1], false);
    irq_update();
}

uint32_t cia_sleep_us(uint32_t max)
{
    uint64_t us;

    cia_poll();
    if (irq_line() > ((m68k_get_reg(NULL, M68K_REG_SR) >> 8) & 7u))
        return 0;
    for (int i = 0; i < 2; i++) {
        uint64_t next = cia_next(&s_cia[i]);
        if (next == UINT64_MAX)
            continue;
        us = (next - s_cia[i].now) * 1000000u / ECLOCK_HZ + 1;
        if (us < max)
            max = (uint32_t)us;
    }
    if (audio_wanted()) {
        us = sound_request_us(audio_wanted());
        if (us < max)
            max = (uint32_t)us;
    }
    return max < 100 ? 100 : max;   /* no busy host at very high rates */
}

void cia_slept(void)
{
    cia_sync(&s_cia[0], true);
    cia_sync(&s_cia[1], true);
    irq_update();
}

bool cia_slice_was_cut(void)
{
    bool cut = s_slice_cut;
    s_slice_cut = false;
    return cut;
}

int cia_limit_slice(int cycles)
{
    uint64_t next = next_cycle(), now = vclock_cycles();

    if (next == UINT64_MAX || next >= now + (uint64_t)cycles)
        return cycles;
    s_slice_cut = true;
    return next > now ? (int)(next - now) : 1;
}

void irq_vblank(bool on)
{
    s_vblank = on;
    irq_update();
}

bool irq_vblank_waits(void)
{
    return s_vblank;
}

/* the CPU takes an interrupt: VBlank's request ends with it, a CIA's when
 * the handler clears INTREQ */
int cpu_irq_ack(int level)
{
    sound_poll();               /* the handler may change what is played */
    if (level == 3)
        s_vblank = false;
    irq_line();
    return M68K_INT_ACK_AUTOVECTOR;
}

#define PRA_OUTPUTS     0x03u
#define PRA_LED         0x02u           /* 0: bright, the filter is on */
#define PRA_FIR0        0x40u           /* 0: the mouse's left button is held */
#define IS_PRA(address) (((address) & 0x1f01) == 0x0001)

/* the CIA and register at an address: CIA-A on odd addresses with A12 low,
 * CIA-B on even ones with A13 low */
static cia_t *decode(uint32_t address, unsigned *reg)
{
    *reg = (address >> 8) & 15;
    if (*reg < 4 || (*reg > 7 && *reg < 13))
        return NULL;
    if ((address & 0x1001) == 0x0001)
        return &s_cia[0];
    if ((address & 0x2001) == 0x0000)
        return &s_cia[1];
    return NULL;
}

/* register 8, 9 or 10 */
static uint8_t tod_read(unsigned reg)
{
    if (!s_tod_held)
        s_tod = vclock_frames_gone();
    if (reg != 9)
        s_tod_held = reg == 10;
    return (uint8_t)(s_tod >> ((reg - 8) * 8));
}

bool cia_read(uint32_t address, uint8_t *value)
{
    unsigned reg;
    cia_t *c = decode(address, &reg);

    if (IS_PRA(address)) {
        *value = ((uint8_t)~PRA_OUTPUTS & ~(mouse_held(0) ? PRA_FIR0 : 0u)) | s_pra;
        return true;
    }
    if ((address & 0x1001) == 0x0001 && reg >= 8 && reg <= 10) {
        *value = tod_read(reg);
        return true;
    }
    if (!c)
        return false;
    cia_sync(c, false);
    switch (reg) {
        case 4: case 6:
            *value = (uint8_t)c->t[(reg - 4) / 2].count;
            break;
        case 5: case 7:
            *value = (uint8_t)(c->t[(reg - 4) / 2].count >> 8);
            break;
        case 13:                /* reading takes the requests away */
            irq_update();
            *value = c->request | (c->request & c->mask ? ICR_SETCLR : 0);
            c->request = 0;
            for (int k = 0; k < 2; k++)
                if (c->t[k].owed) {
                    c->t[k].owed--;
                    c->request |= (uint8_t)(1u << k);
                }
            slice_end_early();
            break;
        default:
            *value = c->t[reg - 14].cr;
            break;
    }
    return true;
}

bool cia_write(uint32_t address, uint8_t value)
{
    unsigned reg;
    cia_t *c = decode(address, &reg);
    cia_timer_t *t;

    if (IS_PRA(address)) {
        s_pra = value & PRA_OUTPUTS;
        sound_led(!(s_pra & PRA_LED));
        return true;
    }
    if (!c)
        return false;
    cia_sync(c, false);
    c->now = eclock_now();      /* a timer may start here */
    switch (reg) {
        case 4: case 6:
            t = &c->t[(reg - 4) / 2];
            t->latch = (uint16_t)((t->latch & 0xff00u) | value);
            break;
        case 5: case 7:
            t = &c->t[(reg - 4) / 2];
            t->latch = (uint16_t)((t->latch & 0x00ffu) | (value << 8));
            if ((t->cr & (CR_START | CR_ONESHOT)) != CR_START)
                t->count = t->latch;
            if (t->cr & CR_ONESHOT)     /* (re)starts, also a running one */
                t->cr |= CR_START;
            break;
        case 13:
            if (value & ICR_SETCLR)
                c->mask |= value & 0x1f;
            else
                c->mask &= (uint8_t)~value;
            for (int k = 0; k < 2; k++)
                if (!(c->mask & (1u << k)))
                    c->t[k].owed = 0;
            break;
        default:
            t = &c->t[reg - 14];
            t->cr = value & (uint8_t)~CR_LOAD;
            t->owed = 0;
            if (value & CR_LOAD)
                t->count = t->latch;
            break;
    }
    irq_update();
    slice_end_early();
    return true;
}
