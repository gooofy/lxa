/*
 * lxa_memory.h - Inline memory read/write helpers.
 *
 * Defines mread8() and mwrite8() as static inline so they can be inlined
 * into any translation unit that needs them.  Include this header (after
 * lxa_internal.h) in every file that calls these functions directly.
 *
 * Phase 125: lxa.c decomposition.
 * Phase 127: fast-path 16/32-bit helpers for RAM and ROM using bswap.
 */

#ifndef LXA_MEMORY_H
#define LXA_MEMORY_H

#include "lxa_internal.h"
#include "lxa_vclock.h"
#include "lxa_cia.h"
#include <string.h>  /* memcpy */

/*
 * Fast-path helpers: read/write 16 or 32 bits from g_ram[] (big-endian m68k
 * to little-endian host) without going through four mread8() calls.
 * memcpy is used instead of a raw pointer cast to handle unaligned accesses
 * safely (the compiler will emit a single load instruction on x86-64).
 */

static inline uint16_t mread16_ram(uint32_t addr)
{
    uint16_t v;
    memcpy(&v, &g_ram[addr], 2);
    return __builtin_bswap16(v);
}

static inline uint32_t mread32_ram(uint32_t addr)
{
    uint32_t v;
    memcpy(&v, &g_ram[addr], 4);
    return __builtin_bswap32(v);
}

static inline void mwrite16_ram(uint32_t addr, uint16_t value)
{
    uint16_t v = __builtin_bswap16(value);
    memcpy(&g_ram[addr], &v, 2);
}

static inline void mwrite32_ram(uint32_t addr, uint32_t value)
{
    uint32_t v = __builtin_bswap32(value);
    memcpy(&g_ram[addr], &v, 4);
}

/* the same on a host pointer (fast and Zorro III RAM) */
static inline uint16_t mread16_p(const uint8_t *p)
{
    uint16_t v;
    memcpy(&v, p, 2);
    return __builtin_bswap16(v);
}

static inline uint32_t mread32_p(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return __builtin_bswap32(v);
}

static inline void mwrite16_p(uint8_t *p, uint16_t value)
{
    uint16_t v = __builtin_bswap16(value);
    memcpy(p, &v, 2);
}

static inline void mwrite32_p(uint8_t *p, uint32_t value)
{
    uint32_t v = __builtin_bswap32(value);
    memcpy(p, &v, 4);
}

static inline uint16_t mread16_rom(uint32_t addr)
{
    uint16_t v;
    memcpy(&v, &g_rom[addr], 2);
    return __builtin_bswap16(v);
}

static inline uint32_t mread32_rom(uint32_t addr)
{
    uint32_t v;
    memcpy(&v, &g_rom[addr], 4);
    return __builtin_bswap32(v);
}

static inline uint8_t mread8(uint32_t address)
{
    /* Note: Reading from address 0 is valid - it's chip RAM on Amiga.
     * The previous NULL pointer check was removed as it caused false
     * positives with applications that legitimately read from low memory.
     */

    if (__builtin_expect((address >= RAM_START) && (address <= RAM_END), 1))
    {
        uint32_t addr = address - RAM_START;
        return g_ram[addr];
    }
    else if (__builtin_expect((address >= FASTRAM_START) && (address <= FASTRAM_END), 1))
    {
        return g_fastram[address - FASTRAM_START];
    }
    else if (__builtin_expect((address >= ROM_START) && (address <= ROM_END), 0))
    {
        uint32_t addr = address - ROM_START;
        return g_rom[addr];
    }
    else if ((address >= Z3RAM_START) && (address <= Z3RAM_END))
    {
        return g_z3ram[address - Z3RAM_START];
    }
    else if ((address >= EXTROM_START) && (address <= EXTROM_END))
    {
        /* Extended ROM area (A3000/A4000) - return 0 to indicate no extended ROM */
        return 0;
    }
    else if ((address > RAM_END) && (address < CUSTOM_START) &&
             !((address >= CIA_START) && (address <= CIA_END)))   /* CIAs below (Phase 237, exec/buttons) */
    {
        if (address >= GATE_ARRAY_START && address <= GATE_ARRAY_END)
            return gate_array_read(address);
        /* Zorro II space above chip RAM up to the custom chips: no memory
         * (programs that run past the end of chip RAM, probe for slow or
         * expansion RAM).  Return 0 for reads in this area. */
        DPRINTF (LOG_DEBUG, "lxa: mread8 RAM overflow area 0x%08x -> 0x00\n", address);
        return 0;
    }
    else if ((address >= 0x01000000) && (address <= 0x0FFFFFFF))
    {
        /* 16MB-256MB range - Zorro-III expansion area, return 0xFF (no expansion)
         * This covers addresses 0x01000000-0x0FFFFFFF which are used for:
         * - Zorro-III memory expansion
         * - Fast RAM on accelerator cards
         * Returning 0xFF indicates no memory/expansion present.
         */
        return 0xFF;
    }
    else if ((address >= ZORRO2_AUTOCONFIG_START) && (address <= ZORRO2_AUTOCONFIG_END))
    {
        /* Zorro-II autoconfig space - return 0 (no boards) */
        return 0;
    }
    else if ((address >= SLOWRAM_START) && (address <= SLOWRAM_END))
    {
        /* Slow RAM / Ranger RAM area - return 0 (no expansion memory present) */
        DPRINTF (LOG_DEBUG, "lxa: mread8 Slow RAM area 0x%08x -> 0x00\n", address);
        return 0;
    }
    else if ((address >= RANGER_START) && (address <= RANGER_END))
    {
        /* Ranger/expansion RAM area - return 0 (no expansion memory present) */
        DPRINTF (LOG_DEBUG, "lxa: mread8 Ranger RAM area 0x%08x -> 0x00\n", address);
        return 0;
    }
    else if ((address >= CIA_START) && (address <= CIA_END))
    {
        /* CIA chip area - return sensible defaults
         * 0xFF = all bits high = no buttons pressed, inactive signals
         */
        if (CIAA_IS_SDR(address))
            return ciaa_read_sdr();
        uint8_t cia;
        if (cia_read(address, &cia))
            return cia;
        DPRINTF (LOG_DEBUG, "lxa: mread8 CIA area 0x%08x -> 0xFF\n", address);
        return 0xff;
    }
    else if ((address >= CUSTOM_START) && (address <= CUSTOM_END))
    {
        /* Phase 31: Custom chip area reads (Denise, Agnus, Paula) */
        uint16_t reg = address - CUSTOM_START;
        uint8_t result = 0;
        
        /* Return sensible defaults for common read registers */
        switch (reg & ~1) {  /* Use even address for word-aligned registers */
            case CUSTOM_REG_VPOSR:    /* beam position (lxa_custom.c) */
            case CUSTOM_REG_VHPOSR:
            {
                uint16_t v = custom_read_beam((uint16_t)(reg & ~1));
                result = (reg & 1) ? (v & 0xFF) : ((v >> 8) & 0xFF);
                break;
            }
            case CUSTOM_REG_JOY0DAT:  /* the mouse (lxa_custom.c) */
            case CUSTOM_REG_POTINP:
            {
                uint16_t v = mouse_read((uint16_t)(reg & ~1));
                result = (reg & 1) ? (v & 0xFF) : ((v >> 8) & 0xFF);
                break;
            }
            case CUSTOM_REG_JOY1DAT:  /* Joystick 1 - no movement */
                result = 0;
                break;
            case CUSTOM_REG_DMACONR:  /* DMA control read - return shadow register */
                /* Bit 14 (BLTBUSY) is always 0 since our blitter executes synchronously */
                result = (reg & 1) ? (g_dmacon & 0xFF) : ((g_dmacon >> 8) & 0xFF);
                break;
            case CUSTOM_REG_DENISEID:
                /* The low byte is Lisa's id, measured (probe exec/chipids).  Programs look at
                 * that one; the high byte is not measured, $FC is an assumption. */
                result = (reg & 1) ? 0xF8 : 0xFC;
                break;
            case CUSTOM_REG_SERDATR:  /* Serial port data and status read */
                /* Bit 13 (TBE) = Transmit Buffer Empty - always set (ready to transmit)
                 * Bit 12 (TSRE) = Transmit Shift Reg Empty - always set
                 * Bit 14 (RBF) = Receive Buffer Full - always 0 (no data received)
                 * Bit 11 (RBF) = not used
                 * Lower bits = received data byte (0)
                 */
                {
                    uint16_t serdatr = 0x3000;  /* TBE + TSRE set */
                    result = (reg & 1) ? (serdatr & 0xFF) : ((serdatr >> 8) & 0xFF);
                }
                break;
            case CUSTOM_REG_INTENAR:  /* Interrupt enable bits read */
                result = (reg & 1) ? (g_intena & 0xFF) : ((g_intena >> 8) & 0xFF);
                break;
            case CUSTOM_REG_INTREQR:  /* Interrupt request bits read */
                sound_poll();
                result = (reg & 1) ? (g_intreq & 0xFF) : ((g_intreq >> 8) & 0xFF);
                break;
            case CUSTOM_REG_ADKCONR:  /* Audio/disk control read */
                result = (reg & 1) ? (g_adkcon & 0xFF) : ((g_adkcon >> 8) & 0xFF);
                break;
            default:
                if ((reg & ~1) >= CUSTOM_REG_COLOR00 &&
                    (reg & ~1) <  CUSTOM_REG_COLOR00 + 64)
                {
                    /* Color registers are write-only on real hardware (reads
                     * return undefined), but exposing the shadow makes
                     * automated tests trivial. */
                    uint32_t idx = ((reg & ~1) - CUSTOM_REG_COLOR00) >> 1;
                    uint16_t v = g_color_regs[idx];
                    result = (reg & 1) ? (v & 0xFF) : ((v >> 8) & 0xFF);
                }
                else
                {
                    result = 0;
                }
                break;
        }
        
        DPRINTF (LOG_DEBUG, "lxa: mread8 CUSTOM (0x%08x/0x%03x) -> 0x%02x\n",
                address, reg, result);
        return result;
    }
    else
    {
        /* 
         * Invalid address - print warning but don't enter debugger.
         * Some programs may read from invalid addresses intentionally
         * (e.g., checking for expansion boards, sentinel values, etc.)
         * Return 0 and let the program continue.
         */
        static int invalid_read_count = 0;
        if (invalid_read_count < 10) {
            uint32_t pc = m68k_get_reg(NULL, M68K_REG_PC);
            LPRINTF (LOG_WARNING, "WARNING: mread8 at invalid address 0x%08x (PC=0x%08x)\n", 
                   address, pc);
            LPRINTF (LOG_WARNING, "  D0=%08x D1=%08x D2=%08x D3=%08x D4=%08x D5=%08x D6=%08x D7=%08x\n",
                   m68k_get_reg(NULL, M68K_REG_D0), m68k_get_reg(NULL, M68K_REG_D1),
                   m68k_get_reg(NULL, M68K_REG_D2), m68k_get_reg(NULL, M68K_REG_D3),
                   m68k_get_reg(NULL, M68K_REG_D4), m68k_get_reg(NULL, M68K_REG_D5),
                   m68k_get_reg(NULL, M68K_REG_D6), m68k_get_reg(NULL, M68K_REG_D7));
            LPRINTF (LOG_WARNING, "  A0=%08x A1=%08x A2=%08x A3=%08x A4=%08x A5=%08x A6=%08x A7=%08x\n",
                   m68k_get_reg(NULL, M68K_REG_A0), m68k_get_reg(NULL, M68K_REG_A1),
                   m68k_get_reg(NULL, M68K_REG_A2), m68k_get_reg(NULL, M68K_REG_A3),
                   m68k_get_reg(NULL, M68K_REG_A4), m68k_get_reg(NULL, M68K_REG_A5),
                   m68k_get_reg(NULL, M68K_REG_A6), m68k_get_reg(NULL, M68K_REG_A7));
            /* Raw instruction bytes around PC */
            {
                uint32_t p;
                LPRINTF (LOG_WARNING, "    bytes near PC:");
                for (p = pc - 4; p < pc + 12; p++) {
                    if (p >= RAM_START && p <= RAM_END) {
                        LPRINTF (LOG_WARNING, " %s%02x", (p == pc) ? "[" : "", g_ram[p - RAM_START]);
                    }
                }
                LPRINTF (LOG_WARNING, "\n");
            }
            /* Stack trace - try to walk return addresses on stack */
            {
                uint32_t a7 = m68k_get_reg(NULL, M68K_REG_A7);
                int i;
                LPRINTF (LOG_WARNING, "  Stack (A7=%08x):", a7);
                for (i = 0; i < 8; i++) {
                    if (a7 + i*4 >= RAM_START && a7 + i*4 <= RAM_END - 3) {
                        uint32_t v = (g_ram[a7 + i*4 - RAM_START] << 24) |
                                     (g_ram[a7 + i*4 - RAM_START + 1] << 16) |
                                     (g_ram[a7 + i*4 - RAM_START + 2] << 8) |
                                     (g_ram[a7 + i*4 - RAM_START + 3]);
                        LPRINTF (LOG_WARNING, " %08x", v);
                    }
                }
                LPRINTF (LOG_WARNING, "\n");
            }
            invalid_read_count++;
            if (invalid_read_count == 10) {
                LPRINTF (LOG_WARNING, "WARNING: suppressing further invalid read warnings\n");
            }
        }
    }

    return 0;
}

static inline void mwrite8(uint32_t address, uint8_t value)
{
    if (__builtin_expect((address >= RAM_START) && (address <= RAM_END), 1))
    {
        uint32_t addr = address - RAM_START;
        g_ram[addr] = value;
    }
    else if (__builtin_expect((address >= FASTRAM_START) && (address <= FASTRAM_END), 1))
    {
        g_fastram[address - FASTRAM_START] = value;
    }
    else if ((address >= Z3RAM_START) && (address <= Z3RAM_END))
    {
        g_z3ram[address - Z3RAM_START] = value;
    }
    else if ((address > RAM_END) && (address < CUSTOM_START) &&
             !((address >= CIA_START) && (address <= CIA_END)))   /* CIAs below (Phase 237, exec/buttons) */
    {
        if (address >= GATE_ARRAY_START && address <= GATE_ARRAY_END)
        {
            gate_array_write(address, value);
            return;
        }
        /* Zorro II space above chip RAM up to the custom chips: no memory.
         * Silently ignore these writes. */
        DPRINTF (LOG_DEBUG, "lxa: mwrite8 RAM overflow area 0x%08x <- 0x%02x (ignored)\n", address, value);
    }
    else if ((address >= 0x01000000) && (address <= 0x0FFFFFFF))
    {
        /* Zorro-III expansion area writes - ignore (no expansion present) */
        DPRINTF (LOG_DEBUG, "lxa: mwrite8 Zorro-III area 0x%08x <- 0x%02x (ignored)\n", address, value);
    }
    else if ((address >= SLOWRAM_START) && (address <= SLOWRAM_END))
    {
        /* Slow RAM area writes - ignore (no expansion memory present) */
        DPRINTF (LOG_DEBUG, "lxa: mwrite8 Slow RAM area 0x%08x <- 0x%02x (ignored)\n", address, value);
    }
    else if ((address >= RANGER_START) && (address <= RANGER_END))
    {
        /* Ranger/expansion RAM area writes - ignore (no expansion memory present) */
        DPRINTF (LOG_DEBUG, "lxa: mwrite8 Ranger RAM area 0x%08x <- 0x%02x (ignored)\n", address, value);
    }
    else if ((address >= ZORRO2_AUTOCONFIG_START) && (address <= ZORRO2_AUTOCONFIG_END))
    {
        /* Zorro-II autoconfig area writes - ignore (no expansion boards) */
        DPRINTF (LOG_DEBUG, "lxa: mwrite8 Zorro-II autoconfig area 0x%08x <- 0x%02x (ignored)\n", address, value);
    }
    else if ((address >= EXTROM_START) && (address <= EXTROM_END))
    {
        /* Extended ROM area writes - ignore (some apps probe this area) */
        DPRINTF (LOG_DEBUG, "lxa: mwrite8 Extended ROM area 0x%08x <- 0x%02x (ignored)\n", address, value);
    }
    else if ((address >= ROM_START) && (address <= ROM_END))
    {
        /* ROM area writes - ignore (ROM is read-only, some apps try to write for various reasons) */
        DPRINTF (LOG_DEBUG, "lxa: mwrite8 ROM area 0x%08x <- 0x%02x (ignored)\n", address, value);
    }
    else if ((address >= CIA_START) && (address <= CIA_END))
    {
        /* CIAs: the timers and the keyboard register; other writes are ignored */
        if (CIAA_IS_SDR(address))
        {
            ciaa_write_sdr(value);
            return;
        }
        if (cia_write(address, value))
            return;
        DPRINTF (LOG_DEBUG, "lxa: mwrite8 CIA area 0x%08x <- 0x%02x (ignored)\n", address, value);
    }
    else if ((address >= CUSTOM_START) && (address <= CUSTOM_END))
    {
        /* the bus carries a byte on both halves: players set AUDxVOL so */
        if ((address & 0xfff) >= 0x0a0 && (address & 0xfff) < 0x0e0)
        {
            _handle_custom_write(address & 0xffe, (uint16_t)(value * 0x0101u));
            return;
        }
        /* Custom chip area - handle via custom write handler (byte writes are rare but possible) */
        DPRINTF (LOG_DEBUG, "lxa: mwrite8 custom area 0x%08x <- 0x%02x (ignored)\n", address, value);
    }
    else
    {
        /* reported a few times only: a program whose exception vectors
         * point nowhere pushes frame after frame through the whole address
         * space (Fish PowerVisor scripts, Phase 237: 585 M lines) */
        static int invalid_write_count = 0;
        if (invalid_write_count < 10) {
            invalid_write_count++;
            LPRINTF (LOG_ERROR, "ERROR: mwrite8 at invalid address 0x%08x\n", address);
            /* the interactive debugger only with -d: in a test it read the
             * shared stdin (Phase 237e: exec/getmsgnull writes through ROM
             * code bytes taken as list pointers; a stray "s" made it step) */
            if (g_debug)
                _debug(m68k_get_reg(NULL, M68K_REG_PC));
        }
        /* ignored like an unmapped bus write; no assert, so debug and
         * coverage builds run the same programs as the release build */
    }
}

#endif /* LXA_MEMORY_H */
