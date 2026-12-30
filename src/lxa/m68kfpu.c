// license:BSD-3-Clause
// copyright-holders:Karl Stenerud, R. Belmont, G. Bartsch
/*
 * m68kfpu.c - the FPU of the 68040 (and of the 68881/68882) for lxa's Musashi
 *
 * Adapted from MAME's src/devices/cpu/m68000/m68kfpu.cpp, revision
 * 09b87967d55cdb020684871afac1db584485fb68 (2026-12-02): packed decimal
 * numbers, condition codes and predicates, FCMP, FGETEXP, the constant ROM,
 * FBcc, FSAVE and FRESTORE, and the frame of the instruction decoder. The rest
 * is lxa's own: addressing modes, FMOVEM, control registers, rounding,
 * FMOD, FSCALE, FSGLMUL/FSGLDIV and the transcendental functions. Changed or
 * left out against MAME: exceptions are never raised and leave no bits in the
 * FPSR, the quotient byte stays as it is, and the cycles are lxa's.
 *
 * Copyright (c) Karl Stenerud, R. Belmont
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

#include <math.h>
#include <stdarg.h>
#include <stdio.h>

#define FPCC_N    0x08000000
#define FPCC_Z    0x04000000
#define FPCC_I    0x02000000
#define FPCC_NAN  0x01000000
#define FPCC_ALL  (FPCC_N | FPCC_Z | FPCC_I | FPCC_NAN)

/* precision of a result: bits 7-6 of the FPCR */
enum { FPU_PREC_X, FPU_PREC_S, FPU_PREC_D };

/* An FPU form that this core does not have must not end the emulator: it says
 * so and takes the F-line exception, as a CPU without that form does. */
static void fpu_unimplemented(const char *format, ...)
{
	static int reported;

	if (reported++ < 5)
	{
		va_list ap;
		va_start(ap, format);
		vfprintf(stderr, format, ap);
		va_end(ap);
	}
	m68ki_exception_1111();
}

/* ------------------------------ Numbers --------------------------------- */

static inline extFloat80_t fx80(uint sign_exp, uint64 signif)
{
	extFloat80_t v;

	v.signExp = sign_exp;
	v.signif = signif;
	return v;
}

#define FX80_NAN   fx80(0x7fff, U64(0xffffffffffffffff))	/* the NaN that the FPU makes */

static inline int fx80_exp(extFloat80_t v)     { return v.signExp & 0x7fff; }
static inline int fx80_is_nan(extFloat80_t v)  { return fx80_exp(v) == 0x7fff && (v.signif << 1) != 0; }
static inline int fx80_is_inf(extFloat80_t v)  { return fx80_exp(v) == 0x7fff && (v.signif << 1) == 0; }
static inline int fx80_is_zero(extFloat80_t v) { return fx80_exp(v) == 0 && v.signif == 0; }

static inline extFloat80_t fx80_quiet(extFloat80_t v)
{
	return fx80(v.signExp, v.signif | (U64(1) << 62));
}

/* "If an external operand is an unnormalized number, the number is normalized
 * before it is used" (M68000PRM, 3.5): SoftFloat does not know such numbers */
static extFloat80_t fx80_normalize_slow(extFloat80_t v)
{
	int exp = fx80_exp(v);
	int shift = v.signif ? __builtin_clzll(v.signif) : exp;

	if (exp == 0 || exp == 0x7fff)
		return v;
	if (shift >= exp)	/* zero or denormalized */
		return fx80(v.signExp & 0x8000, v.signif ? v.signif << (exp - 1) : 0);
	return fx80(v.signExp - shift, v.signif << shift);
}

static inline extFloat80_t fx80_normalize(extFloat80_t v)
{
	return (v.signif >> 63) ? v : fx80_normalize_slow(v);
}

static uint_fast8_t fpu_rounding_mode(void)
{
	/* FPCR bits 5-4: to nearest, to zero, to minus and to plus infinity */
	static const uint8 mode[4] = { softfloat_round_near_even, softfloat_round_minMag,
	                               softfloat_round_min, softfloat_round_max };

	return mode[(REG_FPCR >> 4) & 3];
}

/* The integer bit of an infinity means nothing (M68000PRM, 1.6.4).  An infinity
 * that the FPU makes has a mantissa of zero according to 3.5.2; here the bit is
 * set, as it always was in lxa, which a program sees only in memory.
 * SoftFloat's comparison and remainder want it set in their operands, too. */
static extFloat80_t fx80_result(extFloat80_t v)
{
	return fx80_is_inf(v) ? fx80(v.signExp, U64(1) << 63) : v;
}

/* Round a number whose result is inside the range of the smaller format: 'low'
 * is the number of bits of the mantissa that it does not have */
static inline extFloat80_t fpu_round_mantissa(extFloat80_t v, int low)
{
	const uint64 mask = (U64(1) << low) - 1;
	uint64 m;

	switch (fpu_rounding_mode())
	{
		case softfloat_round_near_even:
			m = v.signif + (mask >> 1) + ((v.signif >> low) & 1);
			break;
		case softfloat_round_min:
			m = v.signif + ((v.signExp & 0x8000) ? mask : 0);
			break;
		case softfloat_round_max:
			m = v.signif + ((v.signExp & 0x8000) ? 0 : mask);
			break;
		default:
			m = v.signif;
	}
	if (m < v.signif)	/* carry: the next power of two */
		return fx80(v.signExp + 1, U64(1) << 63);
	return fx80(v.signExp, m & ~mask);
}

/* Round to the mantissa and the range of single or double precision; only what
 * overflows or gets denormalized needs a conversion */
static inline extFloat80_t fpu_round(extFloat80_t v, int prec)
{
	const uint exp = fx80_exp(v);

	if (prec == FPU_PREC_X || exp == 0x7fff)
		return v;
	if (prec == FPU_PREC_D)
	{
		if (exp - (0x3fff - 1022) <= 2 * 1022)
			return fpu_round_mantissa(v, 11);
		return f64_to_extF80(extF80_to_f64(v));
	}
	if (exp - (0x3fff - 126) <= 2 * 126)
		return fpu_round_mantissa(v, 40);
	return f32_to_extF80(extF80_to_f32(v));
}

typedef extFloat80_t (*fpu_operation)(extFloat80_t, extFloat80_t);

/* One operation, rounded once: "round to odd" keeps in the last bit of the
 * extended result whether something was lost, and fpu_round() rounds that. */
static inline extFloat80_t fpu_arith(fpu_operation op, extFloat80_t a, extFloat80_t b, int prec)
{
	extFloat80_t r;

	if (prec == FPU_PREC_X)
		return fx80_result(op(a, b));
	softfloat_roundingMode = softfloat_round_odd;
	r = op(a, b);
	softfloat_roundingMode = fpu_rounding_mode();
	if (fx80_is_zero(r))	/* exact; the sign of x - x depends on the mode */
		return op(a, b);
	return fx80_result(fpu_round(r, prec));
}

static extFloat80_t fpu_sqrt(extFloat80_t a, extFloat80_t unused)
{
	(void)unused;
	return extF80_sqrt(a);
}

/* FSGLMUL and FSGLDIV round the mantissa to 24 bits, but the exponent has the
 * whole range.  FSGLMUL takes only 24 bits of the operands' mantissas, too.  For
 * FSGLDIV the manual says both that it does and that their other bits count
 * (M68000PRM, 5-112); the reference divides the whole numbers. */
static extFloat80_t fpu_single(fpu_operation op, extFloat80_t a, extFloat80_t b)
{
	extFloat80_t r;

	extF80_roundingPrecision = 32;
	r = op(a, b);
	extF80_roundingPrecision = 80;
	return fx80_result(r);
}

static extFloat80_t fpu_24bits(extFloat80_t v)
{
	return fx80_exp(v) == 0x7fff ? v : fx80(v.signExp, v.signif & U64(0xffffff0000000000));
}

/* FMOVE to a byte, word or longword: a number that is too large becomes the
 * largest one of its sign, a NaN the upper bits of its mantissa (MC68040UM,
 * 9.7.3.2) */
static sint32 fpu_to_int(extFloat80_t v, int bits)
{
	sint32 max = 0x7fffffff >> (32 - bits);
	sint32 r;

	if (fx80_is_nan(v))
		return (sint32)(fx80_quiet(v).signif >> 32) >> (32 - bits);
	if (fx80_is_inf(v))
		return (v.signExp & 0x8000) ? -max - 1 : max;
	r = extF80_to_i32(fx80_normalize(v), fpu_rounding_mode(), false);
	return r > max ? max : r < -max - 1 ? -max - 1 : r;
}

/* ------------------------------- Memory --------------------------------- */

static extFloat80_t load_extended_float80(uint32 ea)
{
	uint sign_exp = m68ki_read_16(ea);
	uint64 hi = m68ki_read_32(ea + 4);

	return fx80(sign_exp, hi << 32 | m68ki_read_32(ea + 8));
}

static void store_extended_float80(uint32 ea, extFloat80_t v)
{
	m68ki_write_16(ea, v.signExp);
	m68ki_write_16(ea + 2, 0);
	m68ki_write_32(ea + 4, (uint32)(v.signif >> 32));
	m68ki_write_32(ea + 8, (uint32)v.signif);
}

/* The address of an operand of 'size' bytes in every memory mode of the
 * 68881/68882; an immediate operand is read where it is in the program, a byte
 * from the lower half of its word.  Returns 0 after an F-line exception for
 * anything else. */
static int fpu_ea(int ea, int size, uint32 *addr)
{
	uint *an = &REG_A[ea & 7];

	switch (ea >> 3)
	{
		case 2:
			*addr = *an;
			return 1;
		case 3:
			*addr = *an;
			*an += (size == 1 && ea == 0x1f) ? 2 : size;	/* A7 stays even */
			return 1;
		case 4:
			*an -= (size == 1 && ea == 0x27) ? 2 : size;
			*addr = *an;
			return 1;
		case 5:
			*addr = *an + MAKE_INT_16(m68ki_read_imm_16());
			return 1;
		case 6:
			*addr = m68ki_get_ea_ix(*an);
			return 1;
	}
	switch (ea)
	{
		case 0x38:
			*addr = MAKE_INT_16(m68ki_read_imm_16());
			return 1;
		case 0x39:
			*addr = m68ki_read_imm_32();
			return 1;
		case 0x3a:
			*addr = m68ki_get_ea_pcdi();
			return 1;
		case 0x3b:
			*addr = m68ki_get_ea_pcix();
			return 1;
		case 0x3c:
			*addr = size == 1 ? REG_PC + 1 : REG_PC;
			REG_PC += size == 1 ? 2 : size;
			return 1;
	}
	fpu_unimplemented("M68kFPU: unhandled addressing mode %02x at %08X\n", ea, REG_PPC);
	return 0;
}

/* Integers and bit patterns of 1, 2 and 4 bytes; also of Dn, and 4 of An */
static int fpu_read(int ea, int size, uint32 *data)
{
	uint32 addr;

	if (ea < 8 || (ea < 16 && size == 4))
	{
		*data = REG_DA[ea];
		return 1;
	}
	if (!fpu_ea(ea, size, &addr))
		return 0;
	*data = size == 1 ? m68ki_read_8(addr) : size == 2 ? m68ki_read_16(addr) : m68ki_read_32(addr);
	return 1;
}

static void fpu_write(int ea, int size, uint32 data)
{
	uint32 addr;

	if (ea < 8 || (ea < 16 && size == 4))
	{
		uint32 mask = 0xffffffffu >> (32 - 8 * size);
		REG_DA[ea] = (REG_DA[ea] & ~mask) | (data & mask);
		return;
	}
	if (!fpu_ea(ea, size, &addr))
		return;
	if (size == 1)
		m68ki_write_8(addr, data & 0xff);
	else if (size == 2)
		m68ki_write_16(addr, data & 0xffff);
	else
		m68ki_write_32(addr, data);
}

static int fpu_read_64(int ea, uint64 *data)
{
	uint32 addr;

	if (!fpu_ea(ea, 8, &addr))
		return 0;
	*data = (uint64)m68ki_read_32(addr) << 32;
	*data |= m68ki_read_32(addr + 4);
	return 1;
}

static void fpu_write_64(int ea, uint64 data)
{
	uint32 addr;

	if (!fpu_ea(ea, 8, &addr))
		return;
	m68ki_write_32(addr, (uint32)(data >> 32));
	m68ki_write_32(addr + 4, (uint32)data);
}

/* --------------------------- Packed decimal ----------------------------- */

static const uint64 pow10_u64[19] =
{
	1U, 10U, 100U, 1000U, 10000U, 100000U, 1000000U, 10000000U,
	100000000U, 1000000000U, U64(10000000000), U64(100000000000), U64(1000000000000),
	U64(10000000000000), U64(100000000000000), U64(1000000000000000), U64(10000000000000000),
	U64(100000000000000000), U64(1000000000000000000)
};

/* 10^n in 128 bits by squaring; the error is a few units of the last of 113
 * bits, far below what is left after rounding to extended precision */
static float128_t f128_pow10(int n)
{
	float128_t r = i32_to_f128(1);
	float128_t p = i32_to_f128(10);

	while (n != 0)
	{
		if (n & 1)
			r = f128_mul(r, p);
		n >>= 1;
		if (n != 0)
			p = f128_mul(p, p);
	}
	return r;
}

/* x * 10^n in 128 bits, in pieces when the power alone would overflow */
static float128_t f128_scale_pow10(float128_t x, int n)
{
	while (n > 4900)
	{
		x = f128_mul(x, f128_pow10(4900));
		n -= 4900;
	}
	while (n < -4900)
	{
		x = f128_div(x, f128_pow10(4900));
		n += 4900;
	}
	return n >= 0 ? f128_mul(x, f128_pow10(n)) : f128_div(x, f128_pow10(-n));
}

/* The conversions work on the magnitude, so the directed rounding modes change
 * places for a negative number */
static uint_fast8_t rounding_mode_for_sign(int sign)
{
	uint_fast8_t mode = fpu_rounding_mode();

	if (sign && mode == softfloat_round_min)
		return softfloat_round_max;
	if (sign && mode == softfloat_round_max)
		return softfloat_round_min;
	return mode;
}

static extFloat80_t load_pack_float80(uint32 ea)
{
	const uint32 dw1 = m68ki_read_32(ea);
	const uint64 digits = (uint64)m68ki_read_32(ea + 4) << 32 | m68ki_read_32(ea + 8);
	const int sign = (dw1 & 0x80000000) ? 0x8000 : 0;
	uint64 mantissa = dw1 & 0xf;
	int exponent, i;
	float128_t x;
	extFloat80_t result;

	/* infinities and NaNs have all ones in the exponent digits */
	if ((dw1 & 0x7fff0000) == 0x7fff0000)
		return fx80(sign | 0x7fff, digits);

	for (i = 60; i >= 0; i -= 4)
		mantissa = mantissa * 10 + ((digits >> i) & 0xf);
	if (mantissa == 0)
		return fx80(sign, 0);

	exponent = ((dw1 >> 24) & 0xf) * 100 + ((dw1 >> 20) & 0xf) * 10 + ((dw1 >> 16) & 0xf);
	if (dw1 & 0x40000000)
		exponent = -exponent;

	/* only the last conversion rounds as the FPCR says */
	softfloat_roundingMode = softfloat_round_near_even;
	x = f128_scale_pow10(ui64_to_f128(mantissa), exponent - 16);
	softfloat_roundingMode = rounding_mode_for_sign(sign);
	result = f128_to_extF80(x);
	softfloat_roundingMode = fpu_rounding_mode();
	result.signExp |= sign;
	return result;
}

/* k > 0 is the number of digits, k <= 0 rounds at 10^k */
static void store_pack_float80(uint32 ea, int k, extFloat80_t v)
{
	uint32 dw1 = (v.signExp & 0x8000) ? 0x80000000 : 0;
	uint64 digits = 0;

	v = fx80_normalize(v);
	if (fx80_exp(v) == 0x7fff)
	{
		dw1 |= 0x7fff0000;
		if (fx80_is_nan(v))
			digits = v.signif;
	}
	else if (v.signif != 0)
	{
		const int exp = fx80_exp(v);
		const int e2 = (exp != 0 ? exp : 1) - 16383 - __builtin_clzll(v.signif);
		const uint_fast8_t mode = rounding_mode_for_sign(v.signExp & 0x8000);
		int decexp = (int)(((sint64)e2 * 30103) / 100000);	/* about log10(v) */
		int sticky = 0, tries, lsd, ndigits;
		uint64 t = 0, quot = 0;
		float128_t x;

		/* scale the magnitude to an integer of 18 digits and note whether
		   something is left behind them; the estimate may be off by one */
		softfloat_roundingMode = softfloat_round_near_even;
		x = extF80_to_f128(fx80(exp, v.signif));
		for (tries = 0; tries < 8; tries++)
		{
			const float128_t q = f128_scale_pow10(x, 17 - decexp);
			t = f128_to_ui64(q, softfloat_round_minMag, false);
			if (t >= pow10_u64[18])
				decexp++;
			else if (t < pow10_u64[17])
				decexp--;
			else
			{
				const float128_t back = ui64_to_f128(t);
				sticky = back.v[0] != q.v[0] || back.v[1] != q.v[1];
				break;
			}
		}
		softfloat_roundingMode = fpu_rounding_mode();

		/* the last digit to keep; there is room for 17 */
		if (k > 17)
			k = 17;
		lsd = k > 0 ? decexp - k + 1 : k;
		ndigits = decexp - lsd + 1;
		if (ndigits > 17)
		{
			ndigits = 17;
			lsd = decexp - 16;
		}

		if (ndigits < 0)	/* all of it is below the last digit */
			quot = mode == softfloat_round_max;
		else
		{
			const uint64 div = pow10_u64[18 - ndigits];
			const uint64 rem = t % div;

			quot = t / div;
			if (mode == softfloat_round_near_even)
				quot += rem > div / 2 || (rem == div / 2 && (sticky || (quot & 1)));
			else if (mode == softfloat_round_max)
				quot += rem != 0 || sticky;
		}

		if (quot != 0)
		{
			int n = 1, aexp, i;

			if (quot == pow10_u64[17])	/* carry out of the first digit */
			{
				quot = pow10_u64[16];
				lsd++;
			}
			while (quot >= pow10_u64[n])
				n++;
			decexp = lsd + n - 1;
			aexp = decexp < 0 ? -decexp : decexp;
			if (decexp < 0)
				dw1 |= 0x40000000;
			/* a fourth digit of the exponent goes into bits 15-12 */
			dw1 |= ((aexp / 1000) % 10) << 12;
			dw1 |= ((aexp / 100) % 10) << 24;
			dw1 |= ((aexp / 10) % 10) << 20;
			dw1 |= (aexp % 10) << 16;
			dw1 |= (uint32)(quot / pow10_u64[n - 1]);
			for (i = 1; i < n; i++)
				digits |= (quot / pow10_u64[n - 1 - i]) % 10 << (64 - 4 * i);
		}
	}

	m68ki_write_32(ea, dw1);
	m68ki_write_32(ea + 4, (uint32)(digits >> 32));
	m68ki_write_32(ea + 8, (uint32)digits);
}

/* --------------------------- Condition codes ---------------------------- */

static inline void set_condition_codes(extFloat80_t v)
{
	uint cc = (v.signExp & 0x8000) ? FPCC_N : 0;

	if (fx80_exp(v) == 0x7fff)
		cc |= (v.signif << 1) ? FPCC_NAN : FPCC_I;
	else if (v.signif == 0)		/* a number is normalized or has the exponent 0 */
		cc |= FPCC_Z;
	REG_FPSR = (REG_FPSR & ~FPCC_ALL) | cc;
}

/* A register is read and written field by field: a copy of the whole struct has
 * to wait until the parts that were just written are in the cache */
static inline extFloat80_t fpu_get(int n)
{
	return fx80(REG_FP[n].signExp, REG_FP[n].signif);
}

static inline void fpu_set(int n, extFloat80_t v)
{
	REG_FP[n].signExp = v.signExp;
	REG_FP[n].signif = v.signif;
}

/* -1 after an F-line exception: there are 32 predicates in a field of 6 bits */
static int test_condition(int condition)
{
	int n = (REG_FPSR & FPCC_N) != 0;
	int z = (REG_FPSR & FPCC_Z) != 0;
	int nan = (REG_FPSR & FPCC_NAN) != 0;

	if (condition > 0x1f)
	{
		fpu_unimplemented("M68kFPU: unknown predicate %02X at %08X\n", condition, REG_PPC);
		return -1;
	}

	/* the upper 16 predicates differ only in the BSUN exception */
	switch (condition & 0x0f)
	{
		case 0x00: return 0;			// F
		case 0x01: return z;			// EQ
		case 0x02: return !(nan || z || n);	// GT
		case 0x03: return z || !(nan || n);	// GE
		case 0x04: return n && !(nan || z);	// LT
		case 0x05: return z || (n && !nan);	// LE
		case 0x06: return !nan && !z;		// GL
		case 0x07: return !nan;			// GLE
		case 0x08: return nan;			// NGLE
		case 0x09: return nan || z;		// NGL
		case 0x0a: return nan || !(n || z);	// NLE
		case 0x0b: return nan || z || !n;	// NLT
		case 0x0c: return nan || (n && !z);	// NGE
		case 0x0d: return nan || z || n;	// NGT
		case 0x0e: return !z;			// NE
		default:   return 1;			// T
	}
}

/* A comparison, not a subtraction: two infinities of one sign are equal, and
 * the infinity bit is never set.  When both are equal, N is the sign. */
static void fpu_compare(extFloat80_t dst, extFloat80_t src)
{
	dst = fx80_result(dst);
	src = fx80_result(src);
	REG_FPSR &= ~FPCC_ALL;
	if (fx80_is_nan(dst) || fx80_is_nan(src))
		REG_FPSR |= FPCC_NAN;
	else if (extF80_eq(dst, src))
		REG_FPSR |= (dst.signExp & 0x8000) ? FPCC_Z | FPCC_N : FPCC_Z;
	else if (extF80_lt(dst, src))
		REG_FPSR |= FPCC_N;
}

/* ------------------------------ Functions ------------------------------- */

/* Transcendental functions use the host's long double, which is the extended
 * format on x86, so that nothing is lost there. */
static long double fx80_to_ld(extFloat80_t v)
{
	int exp = fx80_exp(v);
	long double r;

	if (fx80_is_nan(v))
		return NAN;
	r = exp == 0x7fff ? HUGE_VALL : ldexpl((long double)v.signif, (exp ? exp : 1) - 0x3fff - 63);
	return (v.signExp & 0x8000) ? -r : r;
}

static extFloat80_t ld_to_fx80(long double v)
{
	int sign = signbit(v) ? 0x8000 : 0;
	int exp;
	long double m;

	if (isnan(v))
		return FX80_NAN;
	if (isinf(v))
		return fx80(sign | 0x7fff, 0);
	if (v == 0)
		return fx80(sign, 0);
	m = frexpl(fabsl(v), &exp);	/* 0.5 <= m < 1 */
	exp += 0x3fff - 1;
	if (exp <= 0)			/* denormalized */
		return fx80(sign, (uint64)ldexpl(m, 63 + exp));
	return fx80(sign | exp, (uint64)ldexpl(m, 64));
}

static extFloat80_t fpu_transcendental(int opmode, extFloat80_t source)
{
	long double s = fx80_to_ld(source);

	if (fx80_is_nan(source))
		return fx80_quiet(source);
	switch (opmode)
	{
		case 0x02: s = sinhl(s); break;
		case 0x06: s = log1pl(s); break;
		case 0x08: s = expm1l(s); break;
		case 0x09: s = tanhl(s); break;
		case 0x0a: s = atanl(s); break;
		case 0x0c: s = asinl(s); break;
		case 0x0d: s = atanhl(s); break;
		case 0x0e: s = sinl(s); break;
		case 0x0f: s = tanl(s); break;
		case 0x10: s = expl(s); break;
		case 0x11: s = exp2l(s); break;
		case 0x12: s = powl(10.0L, s); break;
		case 0x14: s = logl(s); break;
		case 0x15: s = log10l(s); break;
		case 0x16: s = log2l(s); break;
		case 0x19: s = coshl(s); break;
		case 0x1c: s = acosl(s); break;
		case 0x1d: s = cosl(s); break;
	}
	return ld_to_fx80(s);
}

/* The exponent of a normalized or denormalized number that is not zero */
static int fpu_exponent(extFloat80_t v)
{
	int exp = fx80_exp(v);

	return (exp ? exp : 1) - 0x3fff - __builtin_clzll(v.signif);
}

static extFloat80_t fpu_getexp(extFloat80_t v)
{
	if (fx80_is_nan(v))
		return fx80_quiet(v);
	if (fx80_is_inf(v))
		return FX80_NAN;
	return fx80_is_zero(v) ? v : i32_to_extF80(fpu_exponent(v));
}

static extFloat80_t fpu_getman(extFloat80_t v)
{
	if (fx80_is_nan(v))
		return fx80_quiet(v);
	if (fx80_is_inf(v))
		return FX80_NAN;
	if (fx80_is_zero(v))
		return v;
	return fx80((v.signExp & 0x8000) | 0x3fff, v.signif << __builtin_clzll(v.signif));
}

/* FREM; x stays as it is when b is infinite */
static extFloat80_t fpu_rem(extFloat80_t a, extFloat80_t b)
{
	return extF80_rem(a, fx80_result(b));
}

/* The remainder of the truncated quotient, made from that of the nearest one:
 * both are exact, so the rounding mode does not matter */
static extFloat80_t fpu_mod(extFloat80_t a, extFloat80_t b)
{
	extFloat80_t r = fpu_rem(a, b);

	if (fx80_exp(r) == 0x7fff)
		return r;
	if (fx80_is_zero(r))
		return fx80(a.signExp & 0x8000, 0);
	if ((r.signExp ^ a.signExp) & 0x8000)
	{
		b.signExp = (b.signExp & 0x7fff) | (a.signExp & 0x8000);
		r = extF80_add(r, b);
	}
	return r;
}

/* dst * 2^(source cut to an integer) */
static extFloat80_t fpu_scale(extFloat80_t dst, extFloat80_t source)
{
	const int sign = dst.signExp & 0x8000;
	int exp;

	if (fx80_is_nan(dst))
		return fx80_quiet(dst);
	if (fx80_is_nan(source))
		return fx80_quiet(source);
	if (fx80_is_inf(source))
		return FX80_NAN;
	if (fx80_is_inf(dst) || fx80_is_zero(dst))
		return dst;

	exp = extF80_to_i32(source, softfloat_round_minMag, false);
	if (exp > 0x10000)
		exp = 0x10000;
	if (exp < -0x10000)
		exp = -0x10000;
	exp += fpu_exponent(dst) + 0x3fff;
	dst = fpu_getman(dst);
	if (exp >= 0x7fff)		/* infinity or the largest number */
		return extF80_mul(fx80(sign | 0x7ffe, dst.signif), fx80(0x7ffe, U64(1) << 63));
	if (exp > 0)
		return fx80(sign | exp, dst.signif);
	/* denormalized: one rounding, by a multiplication with 2^-16382 */
	exp += 0x3ffe;
	return extF80_mul(fx80(sign | (exp > 0 ? exp : 1), dst.signif), fx80(1, U64(1) << 63));
}

/* FMOVECR; offsets without a constant give 0 */
static extFloat80_t fpu_constant(int offset)
{
	switch (offset)
	{
		case 0x00: return fx80(0x4000, U64(0xc90fdaa22168c235));	// pi
		case 0x0b: return fx80(0x3ffd, U64(0x9a209a84fbcff798));	// log10(2)
		case 0x0c: return fx80(0x4000, U64(0xadf85458a2bb4a9b));	// e
		case 0x0d: return fx80(0x3fff, U64(0xb8aa3b295c17f0bc));	// log2(e)
		case 0x0e: return fx80(0x3ffd, U64(0xde5bd8a937287195));	// log10(e)
		case 0x30: return fx80(0x3ffe, U64(0xb17217f7d1cf79ac));	// ln(2)
		case 0x31: return fx80(0x4000, U64(0x935d8dddaaa8ac17));	// ln(10)
		case 0x32: return i32_to_extF80(1);
		case 0x33: return i32_to_extF80(10);
		case 0x34: return i32_to_extF80(100);
		case 0x35: return i32_to_extF80(10000);
		case 0x36: return i32_to_extF80(100000000);
		case 0x37: return fx80(0x4034, U64(0x8e1bc9bf04000000));	// 10^16
		case 0x38: return fx80(0x4069, U64(0x9dc5ada82b70b59e));	// 10^32
		case 0x39: return fx80(0x40d3, U64(0xc2781f49ffcfa6d5));	// 10^64
		case 0x3a: return fx80(0x41a8, U64(0x93ba47c980e98ce0));	// 10^128
		case 0x3b: return fx80(0x4351, U64(0xaa7eebfb9df9de8e));	// 10^256
		case 0x3c: return fx80(0x46a3, U64(0xe319a0aea60e91c7));	// 10^512
		case 0x3d: return fx80(0x4d48, U64(0xc976758681750c17));	// 10^1024
		case 0x3e: return fx80(0x5a92, U64(0x9e8b3b5dc53d5de5));	// 10^2048
		case 0x3f: return fx80(0x7525, U64(0xc46052028a20979b));	// 10^4096
		default:   return fx80(0, 0);
	}
}

/* ----------------------------- Instructions ----------------------------- */

/* The source operand of an operation in memory, Dn or the program */
static int fpu_load(int format, int ea, extFloat80_t *v)
{
	uint32 d, addr;
	uint64 q;

	switch (format)
	{
		case 0:		// longword
			if (!fpu_read(ea, 4, &d))
				return 0;
			*v = i32_to_extF80((sint32)d);
			return 1;
		case 1:		// single
			if (!fpu_read(ea, 4, &d))
				return 0;
			*v = f32_to_extF80((float32_t){ d });
			return 1;
		case 2:		// extended
			if (!fpu_ea(ea, 12, &addr))
				return 0;
			*v = fx80_normalize(load_extended_float80(addr));
			return 1;
		case 3:		// packed decimal
			if (!fpu_ea(ea, 12, &addr))
				return 0;
			*v = load_pack_float80(addr);
			return 1;
		case 4:		// word
			if (!fpu_read(ea, 2, &d))
				return 0;
			*v = i32_to_extF80((sint16)d);
			return 1;
		case 5:		// double
			if (!fpu_read_64(ea, &q))
				return 0;
			*v = f64_to_extF80((float64_t){ q });
			return 1;
		default:	// byte
			if (!fpu_read(ea, 1, &d))
				return 0;
			*v = i32_to_extF80((sint8)d);
			return 1;
	}
}

static void fpgen_rm_reg(uint16 w2)
{
	int rm = (w2 >> 14) & 1;
	int src = (w2 >> 10) & 7;
	int dst = (w2 >> 7) & 7;
	int opmode = w2 & 0x7f;
	int prec = (REG_FPCR >> 6) & 3;
	int cycles = 10;
	extFloat80_t source, d, r;

	if (softfloat_roundingMode != fpu_rounding_mode())
		softfloat_roundingMode = fpu_rounding_mode();
	if (prec == 3)			// undefined
		prec = FPU_PREC_X;
	if (rm && src == 7)		// FMOVECR
	{
		/* only the mantissa is rounded, and nothing overflows (M68000PRM, 5-83) */
		r = fpu_constant(opmode);
		if (prec != FPU_PREC_X && !fx80_is_zero(r))
			r = fpu_round_mantissa(r, prec == FPU_PREC_D ? 11 : 40);
		REG_FP[dst] = r;
		set_condition_codes(REG_FP[dst]);
		USE_CYCLES(4);
		return;
	}
	if (rm)
	{
		extFloat80_t loaded;	/* 'source' itself is to stay in registers */

		if (!fpu_load(src, REG_IR & 0x3f, &loaded))
			return;
		source = fx80(loaded.signExp, loaded.signif);
	}
	else
		source = fx80_normalize(fpu_get(src));
	d = fx80_normalize(fpu_get(dst));

	if (opmode & 0x40)		// the 68040's FSxxx and FDxxx
		prec = (opmode & 0x04) ? FPU_PREC_D : FPU_PREC_S;

	switch (opmode)
	{
		case 0x00:				// FMOVE
			cycles = 4;
			/* fall through */
		case 0x40: case 0x44:			// FSMOVE, FDMOVE
			r = fpu_round(source, prec);
			break;
		/* The next two, FGETEXP and FGETMAN are not rounded to the FPCR's
		   precision: their pages (M68000PRM, 5-46 to 5-56) promise an extended
		   number and say that OVFL and UNFL are cleared */
		case 0x01:				// FINT
			r = fx80_is_inf(source) ? source : extF80_roundToInt(source, softfloat_roundingMode, false);
			break;
		case 0x03:				// FINTRZ
			r = fx80_is_inf(source) ? source : extF80_roundToInt(source, softfloat_round_minMag, false);
			break;
		case 0x04:				// FSQRT
			cycles = 109;
			/* fall through */
		case 0x41: case 0x45:			// FSSQRT, FDSQRT
			r = fpu_arith(fpu_sqrt, source, source, prec);
			break;
		case 0x18:				// FABS
			cycles = 3;
			/* fall through */
		case 0x58: case 0x5c:			// FSABS, FDABS
			r = fpu_round(fx80(source.signExp & 0x7fff, source.signif), prec);
			break;
		case 0x1a:				// FNEG
			cycles = 3;
			/* fall through */
		case 0x5a: case 0x5e:			// FSNEG, FDNEG
			r = fpu_round(fx80(source.signExp ^ 0x8000, source.signif), prec);
			break;
		case 0x1e:				// FGETEXP
			r = fpu_getexp(source);
			break;
		case 0x1f:				// FGETMAN
			r = fpu_getman(source);
			break;
		case 0x02: case 0x06: case 0x08: case 0x09: case 0x0a: case 0x0c: case 0x0d:
		case 0x0e: case 0x0f: case 0x10: case 0x11: case 0x12: case 0x14: case 0x15:
		case 0x16: case 0x19: case 0x1c: case 0x1d:
			r = fpu_round(fpu_transcendental(opmode, source), prec);
			cycles = 110;
			break;
		case 0x30: case 0x31: case 0x32: case 0x33:
		case 0x34: case 0x35: case 0x36: case 0x37:	// FSINCOS
			/* the sine wins when both go to the same register */
			REG_FP[opmode & 7] = fpu_round(fpu_transcendental(0x1d, source), prec);
			r = fpu_round(fpu_transcendental(0x0e, source), prec);
			cycles = 110;
			break;
		case 0x20: case 0x60:			// FDIV, FSDIV
			cycles = 43;
			/* fall through */
		case 0x64:				// FDDIV
			r = fpu_arith(extF80_div, d, source, prec);
			break;
		case 0x21:				// FMOD
			r = fpu_round(fpu_mod(d, source), prec);
			break;
		case 0x22:				// FADD
			cycles = 9;
			/* fall through */
		case 0x62: case 0x66:			// FSADD, FDADD
			r = fpu_arith(extF80_add, d, source, prec);
			break;
		case 0x23: case 0x63:			// FMUL, FSMUL
			cycles = 11;
			/* fall through */
		case 0x67:				// FDMUL
			r = fpu_arith(extF80_mul, d, source, prec);
			break;
		case 0x24:				// FSGLDIV
			r = fpu_single(extF80_div, d, source);
			break;
		case 0x25:				// FREM
			r = fpu_round(fpu_rem(d, source), prec);
			cycles = 43;
			break;
		case 0x26:				// FSCALE
			r = fpu_round(fpu_scale(d, source), prec);
			break;
		case 0x27:				// FSGLMUL
			r = fpu_single(extF80_mul, fpu_24bits(d), fpu_24bits(source));
			break;
		case 0x28:				// FSUB
			cycles = 9;
			/* fall through */
		case 0x68: case 0x6c:			// FSSUB, FDSUB
			r = fpu_arith(extF80_sub, d, source, prec);
			break;
		case 0x38:				// FCMP
			fpu_compare(d, source);
			USE_CYCLES(7);
			return;
		case 0x3a:				// FTST
			set_condition_codes(source);
			USE_CYCLES(7);
			return;
		default:
			fpu_unimplemented("M68kFPU: unimplemented opmode %02X at %08X\n", opmode, REG_PPC);
			return;
	}
	fpu_set(dst, r);
	set_condition_codes(r);
	USE_CYCLES(cycles);
}

static void fmove_reg_mem(uint16 w2)
{
	int ea = REG_IR & 0x3f;
	int k = w2 & 0x7f;
	extFloat80_t v = fpu_get((w2 >> 7) & 7);
	uint32 addr;

	softfloat_roundingMode = fpu_rounding_mode();
	switch ((w2 >> 10) & 7)
	{
		case 0:		// longword
			fpu_write(ea, 4, fpu_to_int(v, 32));
			break;
		case 1:		// single
			fpu_write(ea, 4, extF80_to_f32(fx80_normalize(v)).v);
			break;
		case 2:		// extended
			if (fpu_ea(ea, 12, &addr))
				store_extended_float80(addr, v);
			break;
		case 4:		// word
			fpu_write(ea, 2, fpu_to_int(v, 16));
			break;
		case 5:		// double
			fpu_write_64(ea, extF80_to_f64(fx80_normalize(v)).v);
			break;
		case 6:		// byte
			fpu_write(ea, 1, fpu_to_int(v, 8));
			break;
		case 7:		// packed decimal, k-factor in Dn
			k = REG_D[(k >> 4) & 7] & 0x7f;
			/* fall through */
		case 3:		// packed decimal
			if (fpu_ea(ea, 12, &addr))
				store_pack_float80(addr, (k ^ 0x40) - 0x40, v);
			break;
	}
	USE_CYCLES(12);
}

/* FMOVE and FMOVEM of FPCR, FPSR and FPIAR: any of them, in this order, to or
 * from consecutive longwords; a single one also with Dn, and FPIAR with An */
static void fmove_fpcr(uint16 w2)
{
	uint *reg[3] = { &REG_FPCR, &REG_FPSR, &REG_FPIAR };
	int ea = REG_IR & 0x3f;
	int to_ea = (w2 >> 13) & 1;
	int list = (w2 >> 10) & 7;
	int count, i;
	uint32 addr = 0;

	if (list == 0)
		list = 1;	/* no register: the 68881 moves FPIAR */
	count = ((list >> 2) & 1) + ((list >> 1) & 1) + (list & 1);
	if (ea >= 16 && !fpu_ea(ea, 4 * count, &addr))
		return;
	for (i = 0; i < 3; i++)
	{
		if (!(list & (4 >> i)))
			continue;
		if (ea < 16)
		{
			if (to_ea)
				REG_DA[ea] = *reg[i];
			else
				*reg[i] = REG_DA[ea];
		}
		else if (to_ea)
			m68ki_write_32(addr, *reg[i]);
		else
			*reg[i] = m68ki_read_32(addr);
		addr += 4;
	}
	REG_FPCR &= 0xfff0;
	USE_CYCLES(ea < 16 ? 10 : 10 * count);
}

/* FMOVEM.X with a list in the instruction or in Dn.  FP0 is always at the lowest
 * address: for -(An) it is bit 0 of the list and stored last, else bit 7 and
 * the first. */
static void fmovem(uint16 w2)
{
	int ea = REG_IR & 0x3f;
	int to_ea = (w2 >> 13) & 1;
	int list = ((w2 & 0x0800) ? REG_D[(w2 >> 4) & 7] : w2) & 0xff;
	uint *an = &REG_A[ea & 7];
	uint32 addr;
	int i;

	if ((ea >> 3) == 4)
	{
		if (!to_ea)
		{
			fpu_unimplemented("M68kFPU: FMOVEM -(An) to registers at %08X\n", REG_PPC);
			return;
		}
		for (i = 7; i >= 0; i--)
		{
			if (list & (1 << i))
			{
				*an -= 12;
				store_extended_float80(*an, REG_FP[i]);
				USE_CYCLES(2);
			}
		}
		return;
	}

	if (!fpu_ea(ea, 0, &addr))
		return;
	for (i = 0; i < 8; i++)
	{
		if (list & (0x80 >> i))
		{
			if (to_ea)
				store_extended_float80(addr, REG_FP[i]);
			else
				REG_FP[i] = load_extended_float80(addr);
			addr += 12;
			USE_CYCLES(2);
		}
	}
	if ((ea >> 3) == 3)
		*an = addr;
}

/* FScc <ea>, FDBcc Dn,<label> and FTRAPcc (#<data>) */
static void fscc(void)
{
	int cc = test_condition(OPER_I_16() & 0x3f);
	int ea = REG_IR & 0x3f;

	if (cc < 0)
		return;
	if ((ea >> 3) == 1)			// FDBcc
	{
		uint32 base = REG_PC;
		sint32 offset = MAKE_INT_16(OPER_I_16());
		uint *dn = &REG_D[ea & 7];

		if (!cc)
		{
			uint count = MASK_OUT_ABOVE_16(*dn - 1);

			*dn = MASK_OUT_BELOW_16(*dn) | count;
			if (count != 0xffff)
			{
				m68ki_trace_t0();	/* auto-disable (see m68kcpu.h) */
				m68ki_jump(base + offset);
			}
		}
	}
	else if (ea >= 0x3a && ea <= 0x3c)	// FTRAPcc
	{
		/* a trap returns to the next instruction */
		if (ea == 0x3a)
			OPER_I_16();
		else if (ea == 0x3b)
			OPER_I_32();
		if (cc)
			m68ki_exception_trap(EXCEPTION_TRAPV);
	}
	else
		fpu_write(ea, 1, cc ? 0xff : 0);
	USE_CYCLES(7);
}

static void fbcc16(void)
{
	sint32 offset = MAKE_INT_16(OPER_I_16());

	if (test_condition(REG_IR & 0x3f) > 0)
	{
		m68ki_trace_t0();		/* auto-disable (see m68kcpu.h) */
		m68ki_branch_16(offset - 2);
	}
	USE_CYCLES(7);
}

static void fbcc32(void)
{
	sint32 offset = OPER_I_32();

	if (test_condition(REG_IR & 0x3f) > 0)
	{
		m68ki_trace_t0();		/* auto-disable (see m68kcpu.h) */
		m68ki_branch_32(offset - 4);
	}
	USE_CYCLES(7);
}

void m68040_fpu_op0(void)
{
	uint16 w2;

	m68ki_cpu.fpu_just_reset = 0;
	switch ((REG_IR >> 6) & 3)
	{
		case 1:
			fscc();
			return;
		case 2:
			fbcc16();
			return;
		case 3:
			fbcc32();
			return;
	}
	w2 = OPER_I_16();
	switch (w2 >> 13)
	{
		case 0:		// FPm,FPn
		case 2:		// <ea>,FPn and FMOVECR
			fpgen_rm_reg(w2);
			break;
		case 3:		// FPm,<ea>
			fmove_reg_mem(w2);
			break;
		case 4:
		case 5:
			fmove_fpcr(w2);
			break;
		case 6:
		case 7:
			fmovem(w2);
			break;
		default:
			fpu_unimplemented("M68kFPU: unimplemented subop %d at %08X\n", w2 >> 13, REG_PPC);
	}
}

/* --------------------------- FSAVE, FRESTORE ---------------------------- */

/* A frame is one longword for the 68040 and in the reset (null) state, and 28
 * bytes for a 68881/68882 that is idle */
static uint32 fpu_frame_size(void)
{
	return m68ki_cpu.fpu_just_reset || CPU_TYPE_IS_040_PLUS(CPU_TYPE) ? 4 : 28;
}

static void perform_fsave(uint32 addr)
{
	uint32 offset;

	if (m68ki_cpu.fpu_just_reset)
		m68ki_write_32(addr, 0);
	else if (CPU_TYPE_IS_040_PLUS(CPU_TYPE))
		m68ki_write_32(addr, 0x41000000);
	else
	{
		m68ki_write_32(addr, 0x1f180000);	// 68881, version $1f
		for (offset = 4; offset < 24; offset += 4)
			m68ki_write_32(addr + offset, 0);
		m68ki_write_32(addr + 24, 0x70000000);	// flags of the bus interface
	}
}

/* A null frame resets the FPU: its registers are NaNs, the control registers 0 */
static void do_frestore_null(void)
{
	int i;

	REG_FPCR = 0;
	REG_FPSR = 0;
	REG_FPIAR = 0;
	for (i = 0; i < 8; i++)
		REG_FP[i] = FX80_NAN;

	/* Mac IIci at 408458e6 wants an FSAVE of a just-restored null frame to
	   be a null frame, too */
	m68ki_cpu.fpu_just_reset = 1;
}

void m68040_fpu_op1(void)
{
	int ea = REG_IR & 0x3f;
	int restore = (REG_IR >> 6) & 3;
	uint *an = &REG_A[ea & 7];
	uint32 addr, head;

	if (restore > 1 || ea < 16)
	{
		fpu_unimplemented("M68kFPU: %s, mode %02x at %08X\n",
		                  restore > 1 ? "unimplemented operation" : restore ? "FRESTORE" : "FSAVE",
		                  ea, REG_PPC);
		return;
	}
	if (ea > 0x39)
	{
		m68ki_exception_illegal();
		return;
	}

	if (!restore)
	{
		uint32 size = fpu_frame_size();

		if (!fpu_ea(ea, size, &addr))
			return;
		perform_fsave(addr);
		return;
	}

	if ((ea >> 3) == 3 || (ea >> 3) == 4)
		addr = *an;
	else if (!fpu_ea(ea, 4, &addr))
		return;
	head = m68ki_read_32(addr);
	if (head & 0xff000000)
		m68ki_cpu.fpu_just_reset = 0;
	else
		do_frestore_null();
	/* the second byte is the size of what follows the first longword */
	if ((ea >> 3) == 3)
		*an += 4 + ((head & 0xff000000) ? (head >> 16) & 0xff : 0);
}
