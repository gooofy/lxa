// license:BSD-3-Clause
// copyright-holders:R. Belmont, Hans Ostermeyer, Sven Schnelle, G. Bartsch
/*
 * m68kmmu.h - the MMU of the 68030 for lxa's Musashi, as far as lxa has it
 *
 * Adapted from MAME's src/devices/cpu/m68000/m68kmmu.h, revision
 * 09b87967d55cdb020684871afac1db584485fb68 (2026-12-02; the file is of
 * 2026-09-29).  Left out against MAME: the translation cache, protection and
 * the bits for used and modified pages, bus errors, transparent translation
 * (its registers only keep their values), PLOAD, PTEST and the 68040's MMU.
 * A table layout that this does not know turns the translation off instead of
 * ending the emulator (Enforcer's, for example).
 *
 * Copyright (c) R. Belmont, Hans Ostermeyer, Sven Schnelle
 * Copyright (c) 2025-2026 G. Bartsch
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
 * IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
 * TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
 * PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
 * TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/* types of descriptors */
#define M68K_MMU_DF_DT              0x00000003
#define M68K_MMU_DF_DT_INVALID      0x00000000
#define M68K_MMU_DF_DT_PAGE         0x00000001
#define M68K_MMU_DF_DT_TABLE_4BYTE  0x00000002
#define M68K_MMU_DF_DT_TABLE_8BYTE  0x00000003
#define M68K_MMU_DF_ADDR_MASK       0xfffffff0
#define M68K_MMU_DF_PAGE_MASK       0xffffff00

/* bits of the translation control register */
#define M68K_MMU_TC_ENABLE          0x80000000
#define M68K_MMU_TC_SRE             0x02000000
#define M68K_MMU_TC_FCL             0x01000000

static uint pmmu_give_up(uint addr_in, uint type, int level)
{
	static int reported;

	if (reported++ < 5)
		fprintf(stderr, "680x0 PMMU: unhandled descriptor type %u at level %d (TC %08x, address %08x, PC %x): translation disabled\n",
		        type, level, m68ki_cpu.mmu_tc, addr_in, REG_PPC);
	m68ki_cpu.pmmu_enabled = 0;
	return addr_in;
}

/* pmmu_translate_addr: perform 68851/68030-style PMMU address translation
 * with up to three levels of tables (TIA, TIB, TIC) */
uint pmmu_translate_addr(uint addr_in)
{
	const uint tc = m68ki_cpu.mmu_tc;
	int shift = (tc >> 16) & 0xf;		/* bits at the top to ignore */
	uint addr = addr_in << shift;
	uint table, type;
	int level = 0;

	/* the supervisor has a table of its own if SRE is set */
	if ((tc & M68K_MMU_TC_SRE) && FLAG_S)
	{
		table = m68ki_cpu.mmu_srp_aptr;
		type = m68ki_cpu.mmu_srp_limit & M68K_MMU_DF_DT;
	}
	else
	{
		table = m68ki_cpu.mmu_crp_aptr;
		type = m68ki_cpu.mmu_crp_limit & M68K_MMU_DF_DT;
	}
	if ((tc & M68K_MMU_TC_FCL) || type == M68K_MMU_DF_DT_PAGE)
		return pmmu_give_up(addr_in, type, level);

	while (type != M68K_MMU_DF_DT_PAGE)
	{
		const int indexbits = level < 3 ? (tc >> (12 - 4 * level)) & 0xf : 0;
		uint entry;

		if (type == M68K_MMU_DF_DT_INVALID || !indexbits)
			return pmmu_give_up(addr_in, type, level);

		entry = table & M68K_MMU_DF_ADDR_MASK;
		if (type == M68K_MMU_DF_DT_TABLE_4BYTE)
		{
			table = m68k_read_memory_32(entry + ((addr >> (32 - indexbits)) << 2));
			type = table & M68K_MMU_DF_DT;
		}
		else
		{
			entry += (addr >> (32 - indexbits)) << 3;
			type = m68k_read_memory_32(entry) & M68K_MMU_DF_DT;
			table = m68k_read_memory_32(entry + 4);
		}
		addr <<= indexbits;
		shift += indexbits;
		level++;
	}
	return (table & M68K_MMU_DF_PAGE_MASK) + (shift < 32 ? addr >> shift : 0);
}

/* PMOVE from a register of the MMU */
static void m68851_pmove_get(uint ea, uint modes)
{
	switch ((modes >> 10) & 0x3f)
	{
	case 0x02:	// transparent translation register 0
		fpu_write(ea, 4, m68ki_cpu.mmu_tt0);
		break;
	case 0x03:	// transparent translation register 1
		fpu_write(ea, 4, m68ki_cpu.mmu_tt1);
		break;
	case 0x10:	// translation control register
		fpu_write(ea, 4, m68ki_cpu.mmu_tc);
		break;
	case 0x12:	// supervisor root pointer
		fpu_write_64(ea, (uint64)m68ki_cpu.mmu_srp_limit << 32 | m68ki_cpu.mmu_srp_aptr);
		break;
	case 0x13:	// CPU root pointer
		fpu_write_64(ea, (uint64)m68ki_cpu.mmu_crp_limit << 32 | m68ki_cpu.mmu_crp_aptr);
		break;
	default:
		fprintf(stderr, "680x0: PMOVE from unknown MMU register %x, PC %x\n", (modes >> 10) & 0x3f, REG_PPC);
		break;
	}
}

/* PMOVE to a register of the MMU */
static void m68851_pmove_put(uint ea, uint modes)
{
	uint32 v;
	uint64 root;

	switch ((modes >> 10) & 0x3f)
	{
	case 0x02:
		if (fpu_read(ea, 4, &v))
			m68ki_cpu.mmu_tt0 = v;
		break;
	case 0x03:
		if (fpu_read(ea, 4, &v))
			m68ki_cpu.mmu_tt1 = v;
		break;
	case 0x10:
		if (fpu_read(ea, 4, &v))
		{
			m68ki_cpu.mmu_tc = v;
			m68ki_cpu.pmmu_enabled = (v & M68K_MMU_TC_ENABLE) != 0;
		}
		break;
	case 0x12:
		if (fpu_read_64(ea, &root))
		{
			m68ki_cpu.mmu_srp_limit = root >> 32;
			m68ki_cpu.mmu_srp_aptr = (uint32)root;
		}
		break;
	case 0x13:
		if (fpu_read_64(ea, &root))
		{
			m68ki_cpu.mmu_crp_limit = root >> 32;
			m68ki_cpu.mmu_crp_aptr = (uint32)root;
		}
		break;
	default:
		fprintf(stderr, "680x0: PMOVE to unknown MMU register %x, PC %x\n", (modes >> 10) & 0x3f, REG_PPC);
		break;
	}
}

/* m68881_mmu_ops: COP 0 MMU opcode handling */
void m68881_mmu_ops(void)
{
	const uint ea = REG_IR & 0x3f;
	uint modes;
	uint32 v;

	if ((REG_IR & 0xff80) == 0xf080)
	{
		fprintf(stderr, "680x0: unhandled PBcc\n");
		return;
	}
	if ((REG_IR >> 9) & 0x7)	// 1111000xxxXXXXXX, xxx is the instruction family
	{
		fprintf(stderr, "680x0: unknown PMMU instruction group %d\n", (REG_IR >> 9) & 0x7);
		return;
	}

	modes = OPER_I_16();
	if ((modes & 0xfde0) == 0x2000)
		fprintf(stderr, "680x0: unhandled PLOAD\n");
	else if ((modes & 0xe200) == 0x2000)
		;	/* PFLUSH: there is no translation cache */
	else if (modes == 0xa000)
		fprintf(stderr, "680x0: unhandled PFLUSHR\n");
	else if (modes == 0x2800)
		fprintf(stderr, "680x0: unhandled PVALID1\n");
	else if ((modes & 0xfff8) == 0x2c00)
		fprintf(stderr, "680x0: unhandled PVALID2\n");
	else if ((modes & 0xe000) == 0x8000)
		fprintf(stderr, "680x0: unhandled PTEST\n");
	else if ((modes & 0xe000) == 0x6000)	// PMOVE of the status register, a word
	{
		if (modes & 0x200)
			fpu_write(ea, 2, m68ki_cpu.mmu_sr);
		else if (fpu_read(ea, 2, &v))
			m68ki_cpu.mmu_sr = v;
	}
	else if (modes & 0x200)
		m68851_pmove_get(ea, modes);
	else
		m68851_pmove_put(ea, modes);
}
