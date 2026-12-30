/*
 * The FPU and the MMU of the CPU core, on a machine that is only memory.
 *
 * Many operands: each line of the tables is an operation with thousands of
 * pseudo-random operands and a hash of all results and condition codes.  The
 * hashes hold for arithmetic that is rounded correctly (they were compared with
 * exact rational arithmetic), so they do not depend on who does it.  The
 * transcendental functions are the host's: they are tested with exact cases and,
 * within a tolerance, with values of mpmath.
 */
#include <float.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "unity.h"
#include "m68k.h"

void setUp(void) {}
void tearDown(void) {}

/* ------------------------------ The machine ------------------------------ */

#define CODE 0x1000
#define IN   0x3000
#define OUT  0x3100
#define MASK 0xfffffu

static uint8_t mem[MASK + 1];
static int ended, vector, cycles;

unsigned int m68k_read_memory_8(unsigned int a) { return mem[a & MASK]; }
unsigned int m68k_read_memory_16(unsigned int a) { return m68k_read_memory_8(a) << 8 | m68k_read_memory_8(a + 1); }
unsigned int m68k_read_memory_32(unsigned int a) { return m68k_read_memory_16(a) << 16 | m68k_read_memory_16(a + 2); }
void m68k_write_memory_8(unsigned int a, unsigned int v) { mem[a & MASK] = v; }
void m68k_write_memory_16(unsigned int a, unsigned int v) { m68k_write_memory_8(a, v >> 8); m68k_write_memory_8(a + 1, v); }
void m68k_write_memory_32(unsigned int a, unsigned int v) { m68k_write_memory_16(a, v >> 16); m68k_write_memory_16(a + 2, v); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }
void cpu_instr_callback(int pc) { (void)pc; }
int cpu_irq_ack(int level) { (void)level; return M68K_INT_ACK_AUTOVECTOR; }

/* ILLEGAL ends a program; each exception vector points to one of its own */
int op_illg(int op)
{
    unsigned int pc = m68k_get_reg(NULL, M68K_REG_PPC);

    (void)op;
    vector = pc >= 0x800 && pc < 0xc00 ? (int)(pc - 0x800) / 4 : 0;
    cycles = m68k_cycles_run();
    ended = 1;
    m68k_end_timeslice();
    return 1;
}

static void machine(void)
{
    int v;

    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68040);
    memset(mem, 0, sizeof mem);
    m68k_write_memory_32(0, 0x8000);
    m68k_write_memory_32(4, CODE);
    m68k_pulse_reset();
    for (v = 0; v < 256; v++)
    {
        m68k_write_memory_32(4 * v, 0x800 + 4 * v);
        m68k_write_memory_16(0x800 + 4 * v, 0x4afc);
    }
}

static void run_code(const uint16_t *code, int n)
{
    int i;

    for (i = 0; i < n; i++)
        m68k_write_memory_16(CODE + 2 * i, code[i]);
    m68k_write_memory_16(CODE + 2 * n, 0x4afc);
    m68k_set_reg(M68K_REG_SR, 0x2700);
    m68k_set_reg(M68K_REG_PC, CODE);
    m68k_set_reg(M68K_REG_SP, 0x8000);
    ended = 0;
    vector = -1;
    m68k_execute(4000);
    TEST_ASSERT_TRUE_MESSAGE(ended, "the program did not end");
}

#define RUN(...) do { const uint16_t c_[] = { __VA_ARGS__ }; run_code(c_, (int)(sizeof c_ / 2)); } while (0)

static unsigned int reg(int r) { return m68k_get_reg(NULL, M68K_REG_D0 + r); }
static void set_reg(int r, unsigned int v) { m68k_set_reg(M68K_REG_D0 + r, v); }

typedef struct { uint16_t se; uint64_t m; } ext_t;

static void put_ext(unsigned int a, ext_t v)
{
    m68k_write_memory_32(a, (unsigned int)v.se << 16);
    m68k_write_memory_32(a + 4, (unsigned int)(v.m >> 32));
    m68k_write_memory_32(a + 8, (unsigned int)v.m);
}

static ext_t get_ext(unsigned int a)
{
    ext_t v;

    v.se = m68k_read_memory_16(a);
    v.m = (uint64_t)m68k_read_memory_32(a + 4) << 32 | m68k_read_memory_32(a + 8);
    return v;
}

/* dst op src with this FPCR; leaves the result at OUT and the FPSR behind it */
static void operate(int op, unsigned int fpcr, ext_t dst, ext_t src)
{
    put_ext(IN, dst);
    put_ext(IN + 12, src);
    RUN(0xf239, 0xd0c0, 0, IN,          /* FMOVEM.X IN,FP0-FP1 */
        0xf23c, 0x9000, 0, fpcr,        /* FMOVE.L #fpcr,FPCR */
        0xf23c, 0x8800, 0, 0,           /* FMOVE.L #0,FPSR */
        0xf200, 0x0400 | op,            /* op.X FP1,FP0 */
        0xf239, 0xf080, 0, OUT,         /* FMOVEM.X FP0,OUT */
        0xf239, 0xa800, 0, OUT + 12);   /* FMOVE.L FPSR,OUT+12 */
}

/* FMOVE.<format> FP0,OUT */
static void store(int format, int k, unsigned int fpcr, ext_t v)
{
    put_ext(IN, v);
    memset(mem + OUT, 0, 12);
    RUN(0xf239, 0xd080, 0, IN,
        0xf23c, 0x9000, 0, fpcr,
        0xf239, 0x6000 | format << 10 | (k & 0x7f), 0, OUT);
}

/* FMOVE.<format> IN,FP0 */
static void load(int format, unsigned int fpcr)
{
    RUN(0xf23c, 0x9000, 0, fpcr,
        0xf23c, 0x8800, 0, 0,
        0xf239, 0x4000 | format << 10, 0, IN,
        0xf239, 0xf080, 0, OUT,
        0xf239, 0xa800, 0, OUT + 12);
}

/* ------------------------------- Operands -------------------------------- */

static uint64_t rnd_state;

static uint64_t rnd(void)
{
    rnd_state ^= rnd_state << 13;
    rnd_state ^= rnd_state >> 7;
    rnd_state ^= rnd_state << 17;
    return rnd_state * 0x2545f4914f6cdd1dULL;
}

/* numbers at the edges of the formats; no infinity, NaN or unnormalized one */
static const ext_t edges[] = {
    { 0x0000, 0 }, { 0x3fff, 1ULL << 63 }, { 0x0000, 1 }, { 0x0000, 0x7fffffffffffffffULL },
    { 0x0001, 1ULL << 63 }, { 0x7ffe, 0xffffffffffffffffULL }, { 0x7ffe, 1ULL << 63 },
    { 0x3fff, 0x8000000000000001ULL }, { 0x3ffe, 0xffffffffffffffffULL }, { 0x3ffe, 1ULL << 63 },
    { 0x4000, 0xc90fdaa22168c235ULL }, { 0x3fff, 0x8000008000000000ULL }, { 0x3fff, 0x8000018000000000ULL },
    { 0x3fff, 0x8000000000000400ULL }, { 0x3fff, 0x8000000000000c00ULL }, { 0x407e, 0xffffff0000000000ULL },
    { 0x407e, 0xffffff8000000000ULL }, { 0x3f81, 1ULL << 63 }, { 0x3f6a, 1ULL << 63 }, { 0x3f69, 1ULL << 63 },
    { 0x43fe, 0xfffffffffffff800ULL }, { 0x43fe, 0xfffffffffffffc00ULL }, { 0x3c01, 1ULL << 63 },
    { 0x3bcd, 1ULL << 63 }, { 0x3bcc, 0x8000000000000001ULL }, { 0x401e, 0xffffffff00000000ULL },
    { 0x401d, 0xfffffffe00000000ULL }, { 0x4006, 0xff00000000000000ULL }, { 0x400e, 0xffff000000000000ULL },
};
#define EDGES (int)(sizeof edges / sizeof *edges)

static ext_t operand(void)
{
    uint64_t r = rnd();
    ext_t v;

    if ((r & 15) == 0)
    {
        v = edges[(r >> 8) % EDGES];
        v.se |= (r >> 4 & 1) << 15;
        return v;
    }
    v.m = rnd() | 1ULL << 63;
    switch (r >> 4 & 3)     /* short mantissas give exact results and ties */
    {
        case 1: v.m &= ~0ULL << 11; break;
        case 2: v.m &= ~0ULL << 40; break;
        case 3: v.m &= ~0ULL << 52; break;
    }
    if ((r >> 16 & 7) == 0)
        v.se = 1 + (r >> 32) % 0x7ffe;
    else if ((r >> 16 & 7) < 4)
        v.se = 0x3fff - 1100 + (r >> 32) % 2200;
    else
        v.se = 0x3fff - 36 + (r >> 32) % 72;
    v.se |= (r >> 8 & 1) << 15;
    return v;
}

static uint64_t fnv(uint64_t h, unsigned int a, int n)
{
    while (n--)
        h = (h ^ mem[a++ & MASK]) * 0x100000001b3ULL;
    return h;
}

struct many { const char *name; int op; unsigned int prec; uint64_t hash; };

#define ROUNDS 6000

static int failures;

static void check_hash(const char *name, uint64_t expected, uint64_t got)
{
    if (got != expected)
    {
        printf("%s: expected 0x%016llxULL, got 0x%016llxULL\n", name,
               (unsigned long long)expected, (unsigned long long)got);
        failures++;
    }
}

static void operate_many(const struct many *t, int n)
{
    failures = 0;
    while (n--)
    {
        uint64_t h = 0xcbf29ce484222325ULL;
        int i;

        rnd_state = 88172645463325252ULL;
        for (i = 0; i < ROUNDS; i++)
        {
            ext_t a = operand(), b = operand();

            /* leave out what gives a NaN */
            if (((t->op & 0x3b) == 0x20 || t->op == 0x21 || t->op == 0x24 || t->op == 0x25) && b.m == 0)
                continue;
            if (t->op == 0x04 || t->op == 0x41 || t->op == 0x45)
                b.se &= 0x7fff;
            operate(t->op, t->prec | (i & 3) << 4, a, b);
            h = fnv(h, OUT, 16);
        }
        check_hash(t->name, t->hash, h);
        t++;
    }
    TEST_ASSERT_EQUAL_INT(0, failures);
}

static void test_operations_extended(void)
{
    static const struct many t[] = {
        { "FMOVE", 0x00, 0, 0xdc4c175527e6d6cfULL },
        { "FINT", 0x01, 0, 0xe250b45d05088d43ULL },
        { "FINTRZ", 0x03, 0, 0x98c484eb5d1ad46dULL },
        { "FSQRT", 0x04, 0, 0xde7a4ce0d324f40cULL },
        { "FABS", 0x18, 0, 0xf3938c00eecdb0bfULL },
        { "FNEG", 0x1a, 0, 0x6546ae4fe588bdcfULL },
        { "FGETEXP", 0x1e, 0, 0x537b2d2888e820e4ULL },
        { "FGETMAN", 0x1f, 0, 0x50ebcc5f66f79659ULL },
        { "FDIV", 0x20, 0, 0x1b5df035c0006df4ULL },
        { "FMOD", 0x21, 0, 0xb6d175db5e12cb50ULL },
        { "FADD", 0x22, 0, 0xe2a0596a6c27e099ULL },
        { "FMUL", 0x23, 0, 0x2113174ca617d256ULL },
        { "FREM", 0x25, 0, 0xb25dae2710d5d634ULL },
        { "FSUB", 0x28, 0, 0x7e447d9a6e643448ULL },
        { "FTST", 0x3a, 0, 0xfbd55d2fd753da86ULL },
    };

    machine();
    operate_many(t, (int)(sizeof t / sizeof *t));
}

/* The precision of the FPCR and of the 68040's FSxxx and FDxxx: mantissa and range */
static void test_operations_rounded(void)
{
    static const struct many t[] = {
        { "FMOVE single", 0x00, 0x40, 0xcd7da19c0a9eee28ULL },
        { "FSQRT single", 0x04, 0x40, 0x62af8d7c0851e526ULL },
        { "FABS single", 0x18, 0x40, 0x939e7897a54c1e0dULL },
        { "FDIV single", 0x20, 0x40, 0x0ace5844a95fd0c9ULL },
        { "FMOD single", 0x21, 0x40, 0x26cf86576fe08ad3ULL },
        { "FADD single", 0x22, 0x40, 0xec531b74a27d2385ULL },
        { "FMUL single", 0x23, 0x40, 0xc6cbcf5d12a2d56eULL },
        { "FREM single", 0x25, 0x40, 0x0d269c9070105c50ULL },
        { "FSUB single", 0x28, 0x40, 0xcf403d44f6078f4bULL },
        { "FMOVE double", 0x00, 0x80, 0x2d286dcf1d799439ULL },
        { "FSQRT double", 0x04, 0x80, 0xe63b5bfb58e03622ULL },
        { "FABS double", 0x18, 0x80, 0x64c7d33d800a1dcfULL },
        { "FDIV double", 0x20, 0x80, 0x47c8505649713c18ULL },
        { "FMOD double", 0x21, 0x80, 0x8a32e64d8a5ede74ULL },
        { "FADD double", 0x22, 0x80, 0x59b338d0da939853ULL },
        { "FMUL double", 0x23, 0x80, 0x3c15cbf240dab83dULL },
        { "FREM double", 0x25, 0x80, 0xb28548eeb302e0feULL },
        { "FSUB double", 0x28, 0x80, 0x30a4bb5c0e66f087ULL },
        { "FSMOVE", 0x40, 0x00, 0xcd7da19c0a9eee28ULL },
        { "FSSQRT", 0x41, 0x00, 0x62af8d7c0851e526ULL },
        { "FDMOVE", 0x44, 0x00, 0x2d286dcf1d799439ULL },
        { "FDSQRT", 0x45, 0x00, 0xe63b5bfb58e03622ULL },
        { "FSABS", 0x58, 0x00, 0x939e7897a54c1e0dULL },
        { "FSNEG", 0x5a, 0x00, 0x034b5f77445e0359ULL },
        { "FDABS", 0x5c, 0x00, 0x64c7d33d800a1dcfULL },
        { "FDNEG", 0x5e, 0x00, 0x86a7c01973be99c3ULL },
        { "FSDIV", 0x60, 0x00, 0x0ace5844a95fd0c9ULL },
        { "FSADD", 0x62, 0x00, 0xec531b74a27d2385ULL },
        { "FSMUL", 0x63, 0x00, 0xc6cbcf5d12a2d56eULL },
        { "FDDIV", 0x64, 0x00, 0x47c8505649713c18ULL },
        { "FDADD", 0x66, 0x00, 0x59b338d0da939853ULL },
        { "FDMUL", 0x67, 0x00, 0x3c15cbf240dab83dULL },
        { "FSSUB", 0x68, 0x00, 0xcf403d44f6078f4bULL },
        { "FDSUB", 0x6c, 0x00, 0x30a4bb5c0e66f087ULL },
        { "FSGLDIV", 0x24, 0x00, 0x52e65f1ca19e80c5ULL },
        { "FSCALE", 0x26, 0x00, 0x658345a147d2d3daULL },
        { "FSGLMUL", 0x27, 0x00, 0x9d92701460d9a668ULL },
    };

    machine();
    operate_many(t, (int)(sizeof t / sizeof *t));
}

static void test_formats(void)
{
    static const struct { const char *name; int format; int load; uint64_t hash; } t[] = {
        { "store .S", 1, 0, 0x3ecff4a75445a1a0ULL },
        { "store .X", 2, 0, 0xb34641fae1e704d2ULL },
        { "store .D", 5, 0, 0xb872e0b00cd747c8ULL },
        { "load .L", 0, 1, 0x7a7bc74d1178dfddULL },
        { "load .S", 1, 1, 0xd1c7644e75f6788eULL },
        { "load .X", 2, 1, 0xa735a5beb3f7b915ULL },
        { "load .W", 4, 1, 0x75308bc20388ab53ULL },
        { "load .D", 5, 1, 0x8c414545cd26daddULL },
        { "load .B", 6, 1, 0x02403c8c626fde52ULL },
    };
    unsigned int k;

    machine();
    failures = 0;
    for (k = 0; k < sizeof t / sizeof *t; k++)
    {
        uint64_t h = 0xcbf29ce484222325ULL;
        int i;

        rnd_state = 88172645463325252ULL;
        for (i = 0; i < ROUNDS; i++)
        {
            unsigned int fpcr = (i & 3) << 4;

            if (t[k].load)
            {
                ext_t v = operand();
                uint64_t r = rnd();

                if (t[k].format == 2)
                    put_ext(IN, v);
                else
                {
                    if (t[k].format == 1 && (r >> 55 & 0xff) == 0xff)       /* infinity, NaN */
                        r ^= 1ULL << 55;
                    if (t[k].format == 5 && (r >> 52 & 0x7ff) == 0x7ff)
                        r ^= 1ULL << 52;
                    m68k_write_memory_32(IN, (unsigned int)(r >> 32));
                    m68k_write_memory_32(IN + 4, (unsigned int)r);
                }
                load(t[k].format, fpcr);
                h = fnv(h, OUT, 16);
            }
            else
            {
                store(t[k].format, 0, fpcr, operand());
                h = fnv(h, OUT, 12);
            }
        }
        check_hash(t[k].name, t[k].hash, h);
    }
    TEST_ASSERT_EQUAL_INT(0, failures);
}

/* ------------------------------ Single cases ----------------------------- */

static void check_ext(const char *what, uint16_t se, uint64_t m, unsigned int cc)
{
    ext_t v = get_ext(OUT);
    char msg[160];

    snprintf(msg, sizeof msg, "%s: %04x.%016llx cc %x", what, v.se, (unsigned long long)v.m,
             m68k_read_memory_32(OUT + 12) >> 24);
    TEST_ASSERT_TRUE_MESSAGE(v.se == se && v.m == m && m68k_read_memory_32(OUT + 12) >> 24 == cc, msg);
}

#define ONE   ((ext_t){ 0x3fff, 1ULL << 63 })
#define M_ONE ((ext_t){ 0xbfff, 1ULL << 63 })
#define TWO   ((ext_t){ 0x4000, 1ULL << 63 })
#define ZERO  ((ext_t){ 0, 0 })
#define M_ZERO ((ext_t){ 0x8000, 0 })
#define INF   ((ext_t){ 0x7fff, 0 })
#define SNAN  ((ext_t){ 0xffff, 0x8000000000000001ULL })
#define QNAN  ((ext_t){ 0x7fff, 0xc123456789abcdefULL })

#define CC_N 8
#define CC_Z 4
#define CC_I 2
#define CC_NAN 1

static void test_transcendental_exact(void)
{
    static const int zero_to_zero[] = { 0x02, 0x06, 0x08, 0x09, 0x0a, 0x0c, 0x0d, 0x0e, 0x0f };
    static const int zero_to_one[] = { 0x10, 0x11, 0x12, 0x19, 0x1d };
    static const int one_to_zero[] = { 0x14, 0x15, 0x16, 0x1c };
    unsigned int i;

    machine();
    for (i = 0; i < sizeof zero_to_zero / sizeof(int); i++)
    {
        operate(zero_to_zero[i], 0, TWO, ZERO);
        check_ext("f(0) = 0", 0, 0, CC_Z);
        operate(zero_to_zero[i], 0, TWO, M_ZERO);
        check_ext("f(-0) = -0", 0x8000, 0, CC_N | CC_Z);
    }
    for (i = 0; i < sizeof zero_to_one / sizeof(int); i++)
    {
        operate(zero_to_one[i], 0, TWO, ZERO);
        check_ext("f(0) = 1", 0x3fff, 1ULL << 63, 0);
    }
    for (i = 0; i < sizeof one_to_zero / sizeof(int); i++)
    {
        operate(one_to_zero[i], 0, TWO, ONE);
        check_ext("f(1) = 0", 0, 0, CC_Z);
    }
    operate(0x11, 0, ONE, (ext_t){ 0xc002, 0xa000000000000000ULL });
    check_ext("FTWOTOX -10", 0x3ff5, 1ULL << 63, 0);
    operate(0x16, 0, ONE, (ext_t){ 0x3ff5, 1ULL << 63 });
    check_ext("FLOG2 2^-10", 0xc002, 0xa000000000000000ULL, CC_N);
    operate(0x31, 0, ONE, ZERO);        /* FSINCOS FP1,FP1:FP0 */
    check_ext("FSINCOS, sine", 0, 0, CC_Z);
}

/* A few units of the last place of the host's long double may be wrong */
static void check_near(const char *what, unsigned int a, ext_t expected)
{
    ext_t v = get_ext(a);
    uint64_t tolerance = 4ULL << (LDBL_MANT_DIG < 64 ? 64 - LDBL_MANT_DIG : 0);
    uint64_t d = v.m > expected.m ? v.m - expected.m : expected.m - v.m;
    char msg[160];

    snprintf(msg, sizeof msg, "%s: %04x.%016llx, expected %04x.%016llx", what, v.se, (unsigned long long)v.m,
             expected.se, (unsigned long long)expected.m);
    TEST_ASSERT_TRUE_MESSAGE(v.se == expected.se && d <= tolerance, msg);
}

/* Values of mpmath with 600 bits */
static void test_transcendental_values(void)
{
    static const struct { const char *name; int op; ext_t x, y; } t[] = {
        { "FSINH", 0x02, { 0x3ffe, 0x8000000000000000ULL }, { 0x3ffe, 0x8566807f31dcb652ULL } },
        { "FSINH", 0x02, { 0xc000, 0xc000000000000000ULL }, { 0xc002, 0xa04937384a4d6cdcULL } },
        { "FLOGNP1", 0x06, { 0x3ffe, 0x8000000000000000ULL }, { 0x3ffd, 0xcf991f65fcc25f96ULL } },
        { "FLOGNP1", 0x06, { 0xbffd, 0x8000000000000000ULL }, { 0xbffd, 0x934b1089a6dc93c2ULL } },
        { "FETOXM1", 0x08, { 0x3ffe, 0x8000000000000000ULL }, { 0x3ffe, 0xa61298e1e069bc97ULL } },
        { "FETOXM1", 0x08, { 0xc000, 0x8000000000000000ULL }, { 0xbffe, 0xdd5aaab880fc68c0ULL } },
        { "FTANH", 0x09, { 0x3ffe, 0x8000000000000000ULL }, { 0x3ffd, 0xec9a9ebab4579b29ULL } },
        { "FTANH", 0x09, { 0xbfff, 0xa000000000000000ULL }, { 0xbffe, 0xd9291ddb596f713bULL } },
        { "FATAN", 0x0a, { 0x3ffe, 0x8000000000000000ULL }, { 0x3ffd, 0xed63382b0dda7b45ULL } },
        { "FATAN", 0x0a, { 0xc000, 0xc000000000000000ULL }, { 0xbfff, 0x9fe0bb5bd42affecULL } },
        { "FASIN", 0x0c, { 0x3ffe, 0x8000000000000000ULL }, { 0x3ffe, 0x860a91c16b9b2c23ULL } },
        { "FASIN", 0x0c, { 0xbffe, 0xc000000000000000ULL }, { 0xbffe, 0xd91a98ae3406e041ULL } },
        { "FATANH", 0x0d, { 0x3ffe, 0x8000000000000000ULL }, { 0x3ffe, 0x8c9f53d5681854bbULL } },
        { "FATANH", 0x0d, { 0xbffe, 0xc000000000000000ULL }, { 0xbffe, 0xf913957192d2baa3ULL } },
        { "FSIN", 0x0e, { 0x3ffe, 0x8000000000000000ULL }, { 0x3ffd, 0xf57743a2582f7f44ULL } },
        { "FSIN", 0x0e, { 0xc002, 0xa000000000000000ULL }, { 0x3ffe, 0x8b44f7af9a7a92ceULL } },
        { "FTAN", 0x0f, { 0x3ffe, 0x8000000000000000ULL }, { 0x3ffe, 0x8bda7adf9a3a5219ULL } },
        { "FTAN", 0x0f, { 0xc002, 0xa000000000000000ULL }, { 0xbffe, 0xa5faf9a5f1bc12f0ULL } },
        { "FETOX", 0x10, { 0x3ffe, 0x8000000000000000ULL }, { 0x3fff, 0xd3094c70f034de4cULL } },
        { "FETOX", 0x10, { 0xc002, 0xa000000000000000ULL }, { 0x3ff0, 0xbe6bcdab23e4d4e3ULL } },
        { "FTWOTOX", 0x11, { 0x3ffe, 0x8000000000000000ULL }, { 0x3fff, 0xb504f333f9de6484ULL } },
        { "FTWOTOX", 0x11, { 0xc000, 0xd000000000000000ULL }, { 0x3ffb, 0xd744fccad69d6af4ULL } },
        { "FTENTOX", 0x12, { 0x3ffe, 0x8000000000000000ULL }, { 0x4000, 0xca62c1d6d2da9490ULL } },
        { "FTENTOX", 0x12, { 0xc000, 0xd000000000000000ULL }, { 0x3ff4, 0x936a16674d925ec4ULL } },
        { "FLOGN", 0x14, { 0x3ffe, 0x8000000000000000ULL }, { 0xbffe, 0xb17217f7d1cf79acULL } },
        { "FLOGN", 0x14, { 0x4002, 0xa000000000000000ULL }, { 0x4000, 0x935d8dddaaa8ac17ULL } },
        { "FLOG10", 0x15, { 0x3ffe, 0x8000000000000000ULL }, { 0xbffd, 0x9a209a84fbcff799ULL } },
        { "FLOG10", 0x15, { 0x4002, 0xc000000000000000ULL }, { 0x3fff, 0x8a229c6f1d93f5deULL } },
        { "FLOG2", 0x16, { 0x3ffe, 0xc000000000000000ULL }, { 0xbffd, 0xd47fcb8c0852f0c1ULL } },
        { "FLOG2", 0x16, { 0x4002, 0xa000000000000000ULL }, { 0x4000, 0xd49a784bcd1b8afeULL } },
        { "FCOSH", 0x19, { 0x3ffe, 0x8000000000000000ULL }, { 0x3fff, 0x90560c3157468323ULL } },
        { "FCOSH", 0x19, { 0xc000, 0xc000000000000000ULL }, { 0x4002, 0xa11524beb0c2f252ULL } },
        { "FACOS", 0x1c, { 0x3ffe, 0x8000000000000000ULL }, { 0x3fff, 0x860a91c16b9b2c23ULL } },
        { "FACOS", 0x1c, { 0xbffe, 0xc000000000000000ULL }, { 0x4000, 0x9ace937c9db6192bULL } },
        { "FCOS", 0x1d, { 0x3ffe, 0x8000000000000000ULL }, { 0x3ffe, 0xe0a94032dbea7ceeULL } },
        { "FCOS", 0x1d, { 0xc002, 0xa000000000000000ULL }, { 0xbffe, 0xd6cd64486358f905ULL } },
    };
    unsigned int i;

    machine();
    for (i = 0; i < sizeof t / sizeof *t; i++)
    {
        operate(t[i].op, 0, TWO, t[i].x);
        check_near(t[i].name, OUT, t[i].y);
        TEST_ASSERT_EQUAL_HEX32((t[i].y.se & 0x8000) ? CC_N : 0, m68k_read_memory_32(OUT + 12) >> 24);
        if (t[i].op == 0x0e)            /* FSINCOS FP1,FP2:FP0, the cosine is in FP2 */
        {
            operate(0x32, 0, TWO, t[i].x);
            check_near("FSINCOS, sine", OUT, t[i].y);
            RUN(0xf239, 0xf020, 0, OUT);
            check_near("FSINCOS, cosine", OUT, t[i].x.se == 0x3ffe ? (ext_t){ 0x3ffe, 0xe0a94032dbea7ceeULL }
                                                                  : (ext_t){ 0xbffe, 0xd6cd64486358f905ULL });
        }
    }
}

static void test_infinity_and_nan(void)
{
    machine();
    operate(0x20, 0, ONE, ZERO);
    check_ext("1 / 0", 0x7fff, 1ULL << 63, CC_I);
    operate(0x20, 0, M_ONE, ZERO);
    check_ext("-1 / 0", 0xffff, 1ULL << 63, CC_N | CC_I);
    operate(0x20, 0, ONE, INF);
    check_ext("1 / inf", 0, 0, CC_Z);
    operate(0x00, 0, ONE, INF);
    check_ext("FMOVE inf", 0x7fff, 0, CC_I);
    operate(0x01, 0, ONE, INF);
    check_ext("FINT inf", 0x7fff, 0, CC_I);
    operate(0x22, 0, ONE, QNAN);
    check_ext("1 + NaN", 0x7fff, QNAN.m, CC_NAN);
    operate(0x23, 0, QNAN, ONE);
    check_ext("NaN * 1", 0x7fff, QNAN.m, CC_NAN);
    operate(0x00, 0, ONE, QNAN);
    check_ext("FMOVE NaN", 0x7fff, QNAN.m, CC_NAN);

    /* the NaN that the FPU makes is positive and all ones, of two the
       destination's stays, and a signaling one becomes a quiet one */
    operate(0x20, 0, ZERO, ZERO);
    check_ext("0 / 0", 0x7fff, ~0ULL, CC_NAN);
    operate(0x04, 0, ONE, M_ONE);
    check_ext("FSQRT -1", 0x7fff, ~0ULL, CC_NAN);
    operate(0x26, 0, ONE, INF);
    check_ext("FSCALE 1, inf", 0x7fff, ~0ULL, CC_NAN);
    operate(0x22, 0, SNAN, QNAN);
    check_ext("SNaN + NaN", 0xffff, SNAN.m | 1ULL << 62, CC_N | CC_NAN);
    operate(0x0e, 0, ONE, QNAN);
    check_ext("FSIN NaN", 0x7fff, QNAN.m, CC_NAN);

    /* x - x is -0 when it rounds to minus infinity, in each precision */
    operate(0x28, 0x20, ONE, ONE);
    check_ext("FSUB 1 - 1", 0x8000, 0, CC_N | CC_Z);
    operate(0x28, 0x60, ONE, ONE);
    check_ext("FSUB 1 - 1, single", 0x8000, 0, CC_N | CC_Z);

    /* an operand from memory is normalized */
    put_ext(IN, (ext_t){ 0x4002, 0x0800000000000000ULL });
    load(2, 0);
    check_ext("unnormalized 0.5", 0x3ffe, 1ULL << 63, 0);
}

/* x and 0 stay as they are with an infinite modulus (M68000PRM, 5-70, 5-104),
 * whatever the integer bit of the infinity is */
static void test_remainder_of_infinity(void)
{
    static const int op[] = { 0x21, 0x25 };
    static const ext_t x[] = {
        { 0x3fff, 1ULL << 63 }, { 0xc000, 0xc90fdaa22168c235ULL }, { 0x7ffe, ~0ULL }, { 0x8000, 1 }, { 0, 0 }, { 0x8000, 0 },
    };
    unsigned int o, i, k;

    machine();
    for (o = 0; o < 2; o++)
        for (k = 0; k < 4; k++)
        {
            ext_t inf = { (k & 1) ? 0xffff : 0x7fff, (k & 2) ? 1ULL << 63 : 0 };

            for (i = 0; i < sizeof x / sizeof *x; i++)
            {
                operate(op[o], 0, x[i], inf);
                check_ext("remainder, infinite source", x[i].se, x[i].m,
                          ((x[i].se & 0x8000) ? CC_N : 0) | (x[i].m ? 0 : CC_Z));
            }
            /* the result is rounded like any other */
            operate(op[o], 0x40, x[1], inf);
            check_ext("remainder, single", 0xc000, 0xc90fdb0000000000ULL, CC_N);
            operate(op[o], 0, inf, ONE);
            check_ext("remainder of infinity", 0x7fff, ~0ULL, CC_NAN);
            operate(op[o], 0, inf, inf);
            check_ext("remainder of inf, inf", 0x7fff, ~0ULL, CC_NAN);
            operate(op[o], 0, ONE, ZERO);
            check_ext("remainder, zero source", 0x7fff, ~0ULL, CC_NAN);
        }
}

/* The integer bit of an infinity means nothing */
static void test_compare_infinities(void)
{
    int i, k;

    machine();
    for (i = 0; i < 4; i++)
        for (k = 0; k < 4; k++)
        {
            ext_t a = { (i & 1) ? 0xffff : 0x7fff, (i & 2) ? 1ULL << 63 : 0 };
            ext_t b = { (k & 1) ? 0xffff : 0x7fff, (k & 2) ? 1ULL << 63 : 0 };

            operate(0x38, 0, a, b);
            check_ext("FCMP of infinities", a.se, a.m, ((i & 1) ? CC_N : 0) | ((i & 1) == (k & 1) ? CC_Z : 0));
        }
}

static void test_compare(void)
{
    static const struct { ext_t dst, src; unsigned int cc; } t[] = {
        { { 0x3fff, 1ULL << 63 }, { 0x4000, 1ULL << 63 }, CC_N },
        { { 0x4000, 1ULL << 63 }, { 0x3fff, 1ULL << 63 }, 0 },
        { { 0x4000, 1ULL << 63 }, { 0x4000, 1ULL << 63 }, CC_Z },
        { { 0xbfff, 1ULL << 63 }, { 0x3fff, 1ULL << 63 }, CC_N },
        { { 0x0000, 0 }, { 0x0000, 0 }, CC_Z },
        { { 0x0000, 0 }, { 0x3fff, 1ULL << 63 }, CC_N },
        { { 0x3fff, 1ULL << 63 }, { 0x7fff, ~0ULL }, CC_NAN },
        /* a comparison, not a subtraction: nothing overflows, inf = inf, and I stays clear */
        { { 0x7ffe, ~0ULL }, { 0xfffe, ~0ULL }, 0 },
        { { 0x7fff, 0 }, { 0x7fff, 0 }, CC_Z },
        { { 0xffff, 0 }, { 0xffff, 0 }, CC_N | CC_Z },
        { { 0x7fff, 0 }, { 0x3fff, 1ULL << 63 }, 0 },
        { { 0xbfff, 1ULL << 63 }, { 0xbfff, 1ULL << 63 }, CC_N | CC_Z },
        { { 0x7fff, ~0ULL }, { 0x3fff, 1ULL << 63 }, CC_NAN },
    };
    unsigned int i;

    machine();
    for (i = 0; i < sizeof t / sizeof *t; i++)
    {
        operate(0x38, 0, t[i].dst, t[i].src);
        check_ext("FCMP", t[i].dst.se, t[i].dst.m, t[i].cc);
    }
}

static void fmovecr(int offset, unsigned int fpcr)
{
    RUN(0xf23c, 0x9000, 0, fpcr, 0xf200, 0x5c00 | offset, 0xf239, 0xf080, 0, OUT, 0xf239, 0xa800, 0, OUT + 12);
}

static void test_constants(void)
{
    static const struct { int offset; ext_t v; } t[] = {
        { 0x00, { 0x4000, 0xc90fdaa22168c235ULL } },
        { 0x0b, { 0x3ffd, 0x9a209a84fbcff798ULL } },  /* exact: ...799 */
        { 0x0c, { 0x4000, 0xadf85458a2bb4a9bULL } },
        { 0x0d, { 0x3fff, 0xb8aa3b295c17f0bcULL } },
        { 0x0e, { 0x3ffd, 0xde5bd8a937287195ULL } },
        { 0x0f, { 0x0000, 0x0000000000000000ULL } },
        { 0x30, { 0x3ffe, 0xb17217f7d1cf79acULL } },
        { 0x31, { 0x4000, 0x935d8dddaaa8ac17ULL } },
        { 0x32, { 0x3fff, 0x8000000000000000ULL } },
        { 0x33, { 0x4002, 0xa000000000000000ULL } },
        { 0x34, { 0x4005, 0xc800000000000000ULL } },
        { 0x35, { 0x400c, 0x9c40000000000000ULL } },
        { 0x36, { 0x4019, 0xbebc200000000000ULL } },
        { 0x37, { 0x4034, 0x8e1bc9bf04000000ULL } },
        { 0x38, { 0x4069, 0x9dc5ada82b70b59eULL } },
        { 0x39, { 0x40d3, 0xc2781f49ffcfa6d5ULL } },
        { 0x3a, { 0x41a8, 0x93ba47c980e98ce0ULL } },
        { 0x3b, { 0x4351, 0xaa7eebfb9df9de8eULL } },
        { 0x3c, { 0x46a3, 0xe319a0aea60e91c7ULL } },
        { 0x3d, { 0x4d48, 0xc976758681750c17ULL } },
        { 0x3e, { 0x5a92, 0x9e8b3b5dc53d5de5ULL } },
        { 0x3f, { 0x7525, 0xc46052028a20979bULL } },
        { 0x01, { 0, 0 } },
    };
    static const struct { int offset; unsigned int fpcr; ext_t v; } rounded[] = {
        { 0x00, 0x40, { 0x4000, 0xc90fdb0000000000ULL } },
        { 0x00, 0x50, { 0x4000, 0xc90fda0000000000ULL } },
        { 0x00, 0x60, { 0x4000, 0xc90fda0000000000ULL } },
        { 0x00, 0x70, { 0x4000, 0xc90fdb0000000000ULL } },
        { 0x00, 0x80, { 0x4000, 0xc90fdaa22168c000ULL } },
        { 0x00, 0x90, { 0x4000, 0xc90fdaa22168c000ULL } },
        { 0x00, 0xa0, { 0x4000, 0xc90fdaa22168c000ULL } },
        { 0x00, 0xb0, { 0x4000, 0xc90fdaa22168c800ULL } },
        { 0x0c, 0x40, { 0x4000, 0xadf8540000000000ULL } },
        { 0x0c, 0x50, { 0x4000, 0xadf8540000000000ULL } },
        { 0x0c, 0x60, { 0x4000, 0xadf8540000000000ULL } },
        { 0x0c, 0x70, { 0x4000, 0xadf8550000000000ULL } },
        { 0x0c, 0x80, { 0x4000, 0xadf85458a2bb4800ULL } },
        { 0x0c, 0x90, { 0x4000, 0xadf85458a2bb4800ULL } },
        { 0x0c, 0xa0, { 0x4000, 0xadf85458a2bb4800ULL } },
        { 0x0c, 0xb0, { 0x4000, 0xadf85458a2bb5000ULL } },
        { 0x39, 0x40, { 0x40d3, 0xc2781f0000000000ULL } },
        { 0x39, 0x50, { 0x40d3, 0xc2781f0000000000ULL } },
        { 0x39, 0x60, { 0x40d3, 0xc2781f0000000000ULL } },
        { 0x39, 0x70, { 0x40d3, 0xc278200000000000ULL } },
        { 0x39, 0x80, { 0x40d3, 0xc2781f49ffcfa800ULL } },
        { 0x39, 0x90, { 0x40d3, 0xc2781f49ffcfa000ULL } },
        { 0x39, 0xa0, { 0x40d3, 0xc2781f49ffcfa000ULL } },
        { 0x39, 0xb0, { 0x40d3, 0xc2781f49ffcfa800ULL } },
        { 0x3f, 0x40, { 0x7525, 0xc460520000000000ULL } },
        { 0x3f, 0x50, { 0x7525, 0xc460520000000000ULL } },
        { 0x3f, 0x60, { 0x7525, 0xc460520000000000ULL } },
        { 0x3f, 0x70, { 0x7525, 0xc460530000000000ULL } },
        { 0x3f, 0x80, { 0x7525, 0xc46052028a209800ULL } },
        { 0x3f, 0x90, { 0x7525, 0xc46052028a209000ULL } },
        { 0x3f, 0xa0, { 0x7525, 0xc46052028a209000ULL } },
        { 0x3f, 0xb0, { 0x7525, 0xc46052028a209800ULL } },
        { 0x00, 0xc0, { 0x4000, 0xc90fdaa22168c235ULL } },  /* precision 3 is extended */
        { 0x0f, 0x70, { 0, 0 } },
    };
    unsigned int i;

    machine();
    for (i = 0; i < sizeof t / sizeof *t; i++)
    {
        fmovecr(t[i].offset, 0);
        check_ext("FMOVECR", t[i].v.se, t[i].v.m, t[i].v.m ? 0 : CC_Z);
    }
    for (i = 0; i < sizeof rounded / sizeof *rounded; i++)
    {
        fmovecr(rounded[i].offset, rounded[i].fpcr);
        check_ext("FMOVECR, rounded", rounded[i].v.se, rounded[i].v.m, rounded[i].v.m ? 0 : CC_Z);
    }
}

static void test_integers(void)
{
    static const struct { int format; ext_t v; unsigned int fpcr, out; } t[] = {
        { 0, { 0xc000, 0xa000000000000000ULL }, 0x00, 0xfffffffe },        /* -2.5 */
        { 0, { 0xc000, 0xa000000000000000ULL }, 0x10, 0xfffffffe },
        { 0, { 0xc000, 0xa000000000000000ULL }, 0x20, 0xfffffffd },
        { 0, { 0xc000, 0xa000000000000000ULL }, 0x30, 0xfffffffe },
        { 0, { 0x401e, 0x8000000000000000ULL }, 0x00, 0x7fffffff },        /* 2^31 */
        { 0, { 0xc03e, 0x8000000000000000ULL }, 0x00, 0x80000000 },
        { 4, { 0x4002, 0xf800000000000000ULL }, 0x00, 0x00100000 },        /* 15.5 */
        { 4, { 0xc00e, 0x8000000000000000ULL }, 0x00, 0x80000000 },
        { 6, { 0xc005, 0xfe00000000000000ULL }, 0x00, 0x81000000 },        /* -127 */
        { 4, { 0x400e, 0x8000000000000000ULL }, 0x00, 0x7fff0000 },        /* 32768: the largest */
        { 4, { 0xc010, 0x8000000000000000ULL }, 0x00, 0x80000000 },
        { 6, { 0x4006, 0xff80000000000000ULL }, 0x00, 0x7f000000 },
        { 6, { 0xffff, 0x0000000000000000ULL }, 0x00, 0x80000000 },
        { 0, { 0x7fff, 0x0000000000000000ULL }, 0x00, 0x7fffffff },
        { 0, { 0xffff, 0x8000000000000000ULL }, 0x00, 0x80000000 },
        { 0, { 0x7fff, 0xc123456789abcdefULL }, 0x00, 0xc1234567 },        /* NaN: its upper bits */
        { 4, { 0x7fff, 0xc123456789abcdefULL }, 0x00, 0xc1230000 },
        { 6, { 0xffff, 0x8123456789abcdefULL }, 0x00, 0xc1000000 },
    };
    unsigned int i;

    machine();
    for (i = 0; i < sizeof t / sizeof *t; i++)
    {
        store(t[i].format, 0, t[i].fpcr, t[i].v);
        TEST_ASSERT_EQUAL_HEX32(t[i].out, m68k_read_memory_32(OUT));
    }
}

static void check_packed(uint32_t a, uint32_t b, uint32_t c)
{
    TEST_ASSERT_EQUAL_HEX32(a, m68k_read_memory_32(OUT));
    TEST_ASSERT_EQUAL_HEX32(b, m68k_read_memory_32(OUT + 4));
    TEST_ASSERT_EQUAL_HEX32(c, m68k_read_memory_32(OUT + 8));
}

static void test_packed(void)
{
    machine();
    store(3, 17, 0, (ext_t){ 0x4005, 0xf6e979012b9e7ed4ULL });      /* 123.456... */
    TEST_ASSERT_EQUAL_HEX32(0x00020001, m68k_read_memory_32(OUT));
    store(3, 4, 0, (ext_t){ 0xc005, 0xf700000000000000ULL });       /* -123.5 */
    check_packed(0x80020001, 0x23500000, 0);
    store(3, 5, 0, (ext_t){ 0x3ffa, 0x8000000000000000ULL });       /* 0.03125 */
    check_packed(0x40020003, 0x12500000, 0);
    store(3, 3, 0, (ext_t){ 0xc005, 0xf700000000000000ULL });       /* rounds to even */
    check_packed(0x80020001, 0x24000000, 0);
    store(3, 3, 0x10, (ext_t){ 0xc005, 0xf700000000000000ULL });
    check_packed(0x80020001, 0x23000000, 0);
    store(3, -1, 0x30, (ext_t){ 0x3ffa, 0x8000000000000000ULL });   /* 0.03125 up to 0.1 */
    check_packed(0x40010001, 0, 0);
    store(3, -64, 0, (ext_t){ 0x7ffe, ~0ULL });                     /* 17 digits, exponent 4932 */
    check_packed(0x09324001, 0x18973149, 0x53572318);
    m68k_write_memory_32(IN, 0x80020001);
    m68k_write_memory_32(IN + 4, 0x23500000);
    m68k_write_memory_32(IN + 8, 0);
    load(3, 0);
    check_ext("-123.5", 0xc005, 0xf700000000000000ULL, CC_N);

    /* what is behind the 18th digit decides, too: 12345678901234562 and 501, 500 and 001 */
    store(3, 17, 0x00, (ext_t){ 0x403e, 0xab54a98ceb1ef5c5ULL });
    check_packed(0x00190001, 0x23456789, 0x01234563);
    store(3, 17, 0x00, (ext_t){ 0x403e, 0xab54a98ceb1ef5c4ULL });
    check_packed(0x00190001, 0x23456789, 0x01234562);
    store(3, 17, 0x30, (ext_t){ 0x403e, 0xab54a98ceb1ef3d1ULL });
    check_packed(0x00190001, 0x23456789, 0x01234563);
    store(3, 17, 0x20, (ext_t){ 0x403e, 0xab54a98ceb1ef3d1ULL });
    check_packed(0x00190001, 0x23456789, 0x01234562);
    store(3, 17, 0x30, (ext_t){ 0xc03e, 0xab54a98ceb1ef3d1ULL });       /* negative */
    check_packed(0x80190001, 0x23456789, 0x01234562);
    store(3, 17, 0x20, (ext_t){ 0xc03e, 0xab54a98ceb1ef3d1ULL });
    check_packed(0x80190001, 0x23456789, 0x01234563);
}

/* -0.1 and -1.2345678901234567E-300 are not exact: directed rounding looks at
 * the sign */
static void test_packed_negative(void)
{
    static const uint64_t small[4] = { 0xcccccccccccccccdULL, 0xccccccccccccccccULL, 0xcccccccccccccccdULL, 0xccccccccccccccccULL };
    static const uint64_t tiny[4] = { 0xd3a7f0e0f4483d44ULL, 0xd3a7f0e0f4483d43ULL, 0xd3a7f0e0f4483d44ULL, 0xd3a7f0e0f4483d43ULL };
    int mode;

    machine();
    for (mode = 0; mode < 4; mode++)
    {
        m68k_write_memory_32(IN, 0xc0010001);
        m68k_write_memory_32(IN + 4, 0);
        m68k_write_memory_32(IN + 8, 0);
        load(3, mode << 4);
        check_ext("-0.1", 0xbffb, small[mode], CC_N);
        m68k_write_memory_32(IN, 0xc3000001);
        m68k_write_memory_32(IN + 4, 0x23456789);
        m68k_write_memory_32(IN + 8, 0x01234567);
        load(3, mode << 4);
        check_ext("-1.23E-300", 0xbc1a, tiny[mode], CC_N);
    }
}

/* Emulated time hangs on these */
static void test_cycles(void)
{
    static const struct { int op, cycles; } t[] = {
        { 0x00, 4 }, { 0x01, 10 }, { 0x03, 10 }, { 0x04, 109 }, { 0x18, 3 }, { 0x1a, 3 }, { 0x1e, 10 },
        { 0x1f, 10 }, { 0x0e, 110 }, { 0x10, 110 }, { 0x14, 110 }, { 0x20, 43 }, { 0x21, 10 }, { 0x22, 9 },
        { 0x23, 11 }, { 0x24, 10 }, { 0x25, 43 }, { 0x26, 10 }, { 0x27, 10 }, { 0x28, 9 }, { 0x31, 110 },
        { 0x38, 7 }, { 0x3a, 7 }, { 0x40, 10 }, { 0x41, 10 }, { 0x44, 10 }, { 0x45, 10 }, { 0x58, 10 },
        { 0x5a, 10 }, { 0x5c, 10 }, { 0x5e, 10 }, { 0x60, 43 }, { 0x62, 10 }, { 0x63, 11 }, { 0x64, 10 },
        { 0x66, 10 }, { 0x67, 10 }, { 0x68, 10 }, { 0x6c, 10 },
    };
    unsigned int i;
    int move = 0;

    machine();
    for (i = 0; i < sizeof t / sizeof *t; i++)
    {
        char msg[32];

        snprintf(msg, sizeof msg, "opmode %02x", t[i].op);
        RUN(0xf200, 0x5c32, 0xf200, 0x5cb2, 0xf200, 0x0400 | t[i].op);
        if (i == 0)
            move = cycles;
        TEST_ASSERT_EQUAL_INT_MESSAGE(t[i].cycles - t[0].cycles, cycles - move, msg);
    }
}

/* ---------------------- Addressing modes, FMOVEM ... --------------------- */

static void check_mem(unsigned int a, const char *hex)
{
    char got[200];
    unsigned int n = strlen(hex) / 2, i;

    for (i = 0; i < n; i++)
        sprintf(got + 2 * i, "%02x", mem[(a + i) & MASK]);
    TEST_ASSERT_EQUAL_STRING(hex, got);
}

static void test_addressing_modes(void)
{
    machine();
    set_reg(0, 7);
    set_reg(1, 0x20);                       /* index */
    set_reg(8, 0x4000);
    RUN(0xf200, 0x4000,                     /* FMOVE.L D0,FP0 */
        0xf210, 0x6400,                     /* FMOVE.S FP0,(A0) */
        0xf218, 0x7800,                     /* FMOVE.B FP0,(A0)+ */
        0xf218, 0x7000,                     /* FMOVE.W FP0,(A0)+ */
        0xf228, 0x7400, 0x10,               /* FMOVE.D FP0,(16,A0) */
        0xf230, 0x6800, 0x1800,             /* FMOVE.X FP0,(A0,D1.L) */
        0xf238, 0x6000, 0x4040,             /* FMOVE.L FP0,$4040.W */
        0xf239, 0x6000, 0, 0x4044);         /* FMOVE.L FP0,$4044 */
    check_mem(0x4000, "0700070000");
    TEST_ASSERT_EQUAL_HEX32(0x4003, reg(8));
    check_mem(0x4013, "401c000000000000");
    check_mem(0x4023, "40010000e000000000000000");
    check_mem(0x4040, "0000000700000007");

    set_reg(8, 0x4080);
    RUN(0xf200, 0x4000,
        0xf220, 0x6800,                     /* FMOVE.X FP0,-(A0) */
        0xf220, 0x7400,                     /* FMOVE.D FP0,-(A0) */
        0xf220, 0x7800,                     /* FMOVE.B FP0,-(A0) */
        0xf227, 0x7800,                     /* FMOVE.B FP0,-(A7): even */
        0xf200, 0x7880);                    /* FMOVE.B FP1,D0 */
    TEST_ASSERT_EQUAL_HEX32(0x4080 - 21, reg(8));
    TEST_ASSERT_EQUAL_HEX32(0x7ffe, reg(15));
    TEST_ASSERT_EQUAL_HEX32(7, mem[0x7ffe]);

    /* immediate operands are as long as their format, a byte takes a word */
    RUN(0xf23c, 0x5800, 0x0005,             /* FMOVE.B #5,FP0 */
        0xf23c, 0x5022, 0x0100,             /* FADD.W #256,FP0 */
        0xf23c, 0x4422, 0x3f00, 0,          /* FADD.S #0.5,FP0 */
        0xf23c, 0x5422, 0x3fd0, 0, 0, 0,    /* FADD.D #0.25,FP0 */
        0xf23c, 0x4822, 0x3ffc, 0, 0x8000, 0, 0, 0,     /* FADD.X #0.125,FP0 */
        0xf239, 0x7400, 0, OUT);
    check_mem(OUT, "40705e0000000000");
    RUN(0xf23a, 0x4400, 0x000e,             /* FMOVE.S (14,PC),FP0 */
        0xf239, 0x6000, 0, OUT,             /* FMOVE.L FP0,OUT */
        0x4afc, 0x4afc, 0x4120, 0);         /* 10.0 */
    check_mem(OUT, "0000000a");

    /* there is no FMOVE.X to a data register */
    RUN(0xf200, 0x6800);
    TEST_ASSERT_EQUAL_INT(11, vector);
}

static void test_control_registers(void)
{
    machine();
    set_reg(8, 0x4000);
    set_reg(0, 0xffffffff);
    RUN(0xf200, 0x9000,                     /* FMOVE.L D0,FPCR: 16 bits, the lowest four are 0 */
        0xf23c, 0x8800, 0x0f00, 0x00f8,
        0xf23c, 0x8400, 0x1234, 0x5678,
        0xf218, 0xbc00,                     /* FMOVEM.L FPCR/FPSR/FPIAR,(A0)+ */
        0xf220, 0xac00,                     /* FMOVEM.L FPSR/FPIAR,-(A0) */
        0xf201, 0xa800,                     /* FMOVE.L FPSR,D1 */
        0xf209, 0xa400,                     /* FMOVE.L FPIAR,A1 */
        0xf23c, 0x9000, 0, 0);
    check_mem(0x4000, "0000fff00f0000f812345678");
    TEST_ASSERT_EQUAL_HEX32(0x4004, reg(8));
    TEST_ASSERT_EQUAL_HEX32(0x0f0000f8, reg(1));
    TEST_ASSERT_EQUAL_HEX32(0x12345678, reg(9));
}

static void test_fmovem(void)
{
    machine();
    set_reg(8, 0x4000);
    set_reg(9, 0x4100);
    set_reg(1, 0x41);
    RUN(0xf200, 0x5c32,                     /* FP0 = 1 */
        0xf200, 0x5f34,                     /* FP6 = 100 */
        0xf210, 0xf082,                     /* FMOVEM.X FP0/FP6,(A0) */
        0xf221, 0xe041,                     /* FMOVEM.X FP0/FP6,-(A1): the list is turned */
        0xf218, 0xd028,                     /* FMOVEM.X (A0)+,FP2/FP4 */
        0xf239, 0xf028, 0, OUT,
        0xf221, 0xe810);                    /* FMOVEM.X D1,-(A1) */
    check_mem(0x4000, "3fff00008000000000000000" "40050000c800000000000000");
    check_mem(0x40e8, "3fff00008000000000000000" "40050000c800000000000000");
    check_mem(0x40d0, "3fff00008000000000000000" "40050000c800000000000000");
    check_mem(OUT, "3fff00008000000000000000" "40050000c800000000000000");
    TEST_ASSERT_EQUAL_HEX32(0x4018, reg(8));
    TEST_ASSERT_EQUAL_HEX32(0x40d0, reg(9));
}

static void test_conditions(void)
{
    /* bit p: predicate p is true (M68000PRM, table 3-23); index: N Z I NAN as in the FPSR */
    static const uint32_t truth[16] = {
        0xccccccccu, 0xff00ff00u, 0xccccccccu, 0xff00ff00u,
        0xaaaaaaaau, 0xbf2abf2au, 0xaaaaaaaau, 0xbf2abf2au,
        0xf0f0f0f0u, 0xff00ff00u, 0xf0f0f0f0u, 0xff00ff00u,
        0xaaaaaaaau, 0xbf2abf2au, 0xaaaaaaaau, 0xbf2abf2au,
    };
    int cc, p;

    machine();
    for (cc = 0; cc < 16; cc++)
    {
        uint32_t t = 0;

        for (p = 0; p < 32; p++)
        {
            int expected;

            RUN(0xf23c, 0x8800, cc << 8, 0, 0xf279, p, 0, OUT);  /* FScc OUT */
            expected = mem[OUT];
            t |= (uint32_t)(expected & 1) << p;
            set_reg(0, 5);
            RUN(0xf23c, 0x8800, cc << 8, 0, 0xf280 | p, 6, 0x7001, 0x4e71, 0x4e71);     /* FBcc.W */
            TEST_ASSERT_EQUAL_HEX32(expected ? 5 : 1, reg(0));
            set_reg(0, 5);
            RUN(0xf23c, 0x8800, cc << 8, 0, 0xf2c0 | p, 0, 8, 0x7001, 0x4e71, 0x4e71);  /* FBcc.L */
            TEST_ASSERT_EQUAL_HEX32(expected ? 5 : 1, reg(0));
            RUN(0xf23c, 0x8800, cc << 8, 0, 0xf27a, p, 0x4e71);                         /* FTRAPcc.W */
            TEST_ASSERT_EQUAL_INT(expected ? 7 : 0, vector);
            set_reg(0, 0x10002);
            RUN(0xf23c, 0x8800, cc << 8, 0, 0xf248, p, 0xfffa + 2);                     /* FDBcc D0,itself */
            TEST_ASSERT_EQUAL_HEX32(expected ? 0x10002 : 0x1ffff, reg(0));
        }
        if (t != truth[cc])
        {
            printf("condition codes %x: 0x%08x\n", cc, t);
            TEST_FAIL();
        }
    }
    /* FScc writes to a data register only its lowest byte */
    set_reg(3, 0x12345678);
    RUN(0xf243, 0x000f);
    TEST_ASSERT_EQUAL_HEX32(0x123456ff, reg(3));
    RUN(0xf2a1, 4, 0x4e71);                 /* no such predicate */
    TEST_ASSERT_EQUAL_INT(11, vector);
}

/* The operand of FTRAPcc is skipped, and is not the next instruction (MOVEQ) */
static void test_ftrapcc_operand(void)
{
    static const struct { uint16_t op; int words; } t[] = { { 0xf27a, 1 }, { 0xf27b, 2 }, { 0xf27c, 0 } };
    unsigned int i;
    int taken;

    machine();
    for (i = 0; i < 3; i++)
        for (taken = 0; taken < 2; taken++)
        {
            uint16_t code[5] = { t[i].op, taken ? 0x0f : 0, 0x7201, 0x7401, 0x7601 };    /* MOVEQ #1,D1/D2/D3 */
            int k;

            for (k = 0; k < 4; k++)
                set_reg(k, 0);
            run_code(code, 5);
            TEST_ASSERT_EQUAL_INT(taken ? 7 : 0, vector);
            for (k = 0; k < 3; k++)
                TEST_ASSERT_EQUAL_INT(!taken && k >= t[i].words, reg(1 + k));
            if (taken)      /* the frame has the address of the next instruction */
                TEST_ASSERT_EQUAL_HEX32(CODE + 4 + 2 * t[i].words, m68k_read_memory_32(reg(15) + 2));
        }
}

/* The idle frame of a 68881: 28 bytes */
static void test_fsave_68881(void)
{
#define FRAME "1f180000000000000000000000000000000000000000000070000000"
    machine();
    m68k_set_cpu_type(M68K_CPU_TYPE_68030);     /* a 68020 has no FPU in this core */
    m68k_pulse_reset();
    memset(mem + 0x4000, 0xee, 0x200);
    set_reg(8, 0x4000);
    set_reg(9, 0x4100);
    RUN(0xf310);
    check_mem(0x4000, "00000000eeeeeeee");
    RUN(0xf200, 0x5c32,                 /* FMOVECR #1,FP0 */
        0xf310, 0xf321);                /* FSAVE (A0); FSAVE -(A1) */
    check_mem(0x4000, FRAME "eeeeeeee");
    check_mem(0x40e0, "eeeeeeee" FRAME "eeeeeeee");
    TEST_ASSERT_EQUAL_HEX32(0x40e4, reg(9));

    RUN(0xf359, 0xf239, 0xf080, 0, OUT);        /* FRESTORE (A1)+ takes the whole frame */
    TEST_ASSERT_EQUAL_HEX32(0x4100, reg(9));
    check_mem(OUT, "3fff00008000000000000000");

    /* after a null frame an idle one ends the reset state */
    m68k_write_memory_32(0x4180, 0);
    set_reg(10, 0x4180);
    set_reg(11, 0x4140);
    RUN(0xf35a, 0xf350, 0xf313);        /* FRESTORE (A2)+, (A0); FSAVE (A3) */
    TEST_ASSERT_EQUAL_HEX32(0x4184, reg(10));
    check_mem(0x4140, FRAME);
#undef FRAME
}

static void test_fsave_frestore(void)
{
    machine();
    memset(mem + 0x4000, 0xee, 0x100);
    set_reg(8, 0x4000);
    set_reg(9, 0x4080);
    RUN(0xf310);                            /* FSAVE (A0) after a reset: null */
    check_mem(0x4000, "00000000eeeeeeee");
    RUN(0xf200, 0x5c32, 0xf321, 0xf328, 0x0010);        /* FSAVE -(A1), FSAVE (16,A0): idle */
    check_mem(0x407c, "41000000eeeeeeee");
    check_mem(0x4010, "41000000eeeeeeee");
    TEST_ASSERT_EQUAL_HEX32(0x407c, reg(9));

    /* FRESTORE of an idle frame changes nothing */
    RUN(0xf359, 0xf239, 0xf080, 0, OUT);
    TEST_ASSERT_EQUAL_HEX32(0x4080, reg(9));
    check_mem(OUT, "3fff00008000000000000000");

    /* a null frame resets the FPU: NaNs in the registers, control registers 0 */
    RUN(0xf23c, 0x9000, 0, 0x30, 0xf23c, 0x8800, 0x0f00, 0,
        0xf350, 0xf310, 0xf239, 0xbc00, 0, OUT + 12, 0xf239, 0xf001, 0, OUT);
    check_mem(OUT, "7fff0000ffffffffffffffff000000000000000000000000");
    check_mem(0x4000, "00000000eeeeeeee");

    RUN(0xf300);                            /* FSAVE D0 */
    TEST_ASSERT_EQUAL_INT(11, vector);
}

/* ----------------------------------- MMU --------------------------------- */

/* PMOVE <0x2f00>,SRP; <0x2f08>,CRP; <0x2f10>,TC; read $5004 to D0; TC off */
static void translate(unsigned int tc, unsigned int root, unsigned int type)
{
    m68k_write_memory_32(0x2f00, 0);
    m68k_write_memory_32(0x2f04, 0);
    m68k_write_memory_32(0x2f08, 0x7fff0000 | type);
    m68k_write_memory_32(0x2f0c, root);
    m68k_write_memory_32(0x2f10, tc);
    m68k_write_memory_32(0x2f14, 0);
    set_reg(8, 0x2f00);
    RUN(0xf010, 0x4800, 0xf028, 0x4c00, 8, 0xf028, 0x4000, 0x10,
        0x2039, 0, 0x5004,
        0xf028, 0x4200, 0x20,               /* PMOVE TC,(32,A0) */
        0xf028, 0x4e00, 0x24,               /* PMOVE CRP,(36,A0) */
        0x43e8, 0x14, 0xf011, 0x4000);      /* LEA (20,A0),A1; PMOVE (A1),TC */
}

static void test_mmu(void)
{
    unsigned int i;

    machine();
    m68k_write_memory_32(0x5004, 0x11111111);
    m68k_write_memory_32(0x7004, 0x22222222);

    /* 4 KB pages, TIA 8, TIB 8, TIC 4; long, short and long descriptors.
       $5000 is mapped to $7000 */
    m68k_write_memory_32(0x10000, 0x7fff0002);
    m68k_write_memory_32(0x10004, 0x11000);
    m68k_write_memory_32(0x11000, 0x12003);
    for (i = 0; i < 16; i++)
    {
        m68k_write_memory_32(0x12000 + 8 * i, 0x00000001);
        m68k_write_memory_32(0x12004 + 8 * i, (i == 5 ? 7 : i) << 12);
    }
    translate(0x80c08840, 0x10000, 3);
    TEST_ASSERT_EQUAL_HEX32(0x22222222, reg(0));
    check_mem(0x2f20, "80c088407fff000300010000");

    /* one level of short descriptors: pages of 32 KB in a table that ends early */
    m68k_write_memory_32(0x10000, 0x00000001);
    m68k_write_memory_32(0x10100, 0x00000000);
    translate(0x80c08840, 0x10000, 2);
    TEST_ASSERT_EQUAL_HEX32(0x11111111, reg(0));

    /* PFLUSHA does nothing, and with the translation off nothing is translated */
    RUN(0xf000, 0x2400, 0x2039, 0, 0x5004);
    TEST_ASSERT_EQUAL_HEX32(0x11111111, reg(0));
}

/* The registers for transparent translation only keep their values */
static void test_mmu_transparent(void)
{
    machine();
    m68k_write_memory_32(0x2f00, 0x12345678);
    m68k_write_memory_32(0x2f04, 0x9abcdef0);
    set_reg(8, 0x2f00);
    RUN(0xf010, 0x4c00,                 /* PMOVE (A0),CRP */
        0xf010, 0x0800,                 /* PMOVE (A0),TT0 */
        0xf028, 0x0c00, 4,              /* PMOVE (4,A0),TT1 */
        0xf028, 0x0a00, 8,
        0xf028, 0x0e00, 12,
        0xf028, 0x4e00, 16);
    check_mem(0x2f08, "123456789abcdef0123456789abcdef0");
}

/* A table of short descriptors at 'table' for 16 pages of 4 KB (IS 4, TIA 12, TIB 4);
 * $5000 is mapped to 'page5' */
static void small_table(unsigned int table, unsigned int page5)
{
    unsigned int i;

    m68k_write_memory_32(table, (table + 0x100) | 2);
    for (i = 0; i < 16; i++)
        m68k_write_memory_32(table + 0x100 + 4 * i, (i == 5 ? page5 : i << 12) | 1);
}

#define SMALL_TC 0x80c4c400u

/* The supervisor uses its own root pointer if SRE is set, and only then */
static void test_mmu_supervisor(void)
{
    static const struct { unsigned int sre; int user; uint32_t expected; } t[] = {
        { 0x00000000, 0, 0x11111111 }, { 0x02000000, 0, 0x22222222 }, { 0x02000000, 1, 0x11111111 },
    };
    unsigned int i;

    for (i = 0; i < 3; i++)
    {
        machine();
        m68k_write_memory_32(0x5004, 0x33333333);
        m68k_write_memory_32(0x6004, 0x11111111);
        m68k_write_memory_32(0x7004, 0x22222222);
        small_table(0x10000, 0x6000);           /* CRP */
        small_table(0x11000, 0x7000);           /* SRP */
        m68k_write_memory_32(0x2f00, 0x7fff0002);
        m68k_write_memory_32(0x2f04, 0x11000);
        m68k_write_memory_32(0x2f08, 0x7fff0002);
        m68k_write_memory_32(0x2f0c, 0x10000);
        m68k_write_memory_32(0x2f10, SMALL_TC | t[i].sre);
        m68k_write_memory_32(0x2f14, 0);
        set_reg(8, 0x2f00);
        RUN(0xf010, 0x4800, 0xf028, 0x4c00, 8, 0xf028, 0x4000, 0x10,
            0x027c, t[i].user ? 0xdfff : 0xffff,        /* ANDI #,SR */
            0x2039, 0, 0x5004,
            0xf028, 0x4000, 0x14);
        TEST_ASSERT_EQUAL_HEX32(t[i].expected, reg(0));
    }
}

/* What the MMU does not know (here an invalid root) turns it off, and the program
 * goes on: a root pointer that is valid afterwards does not bring it back */
static void test_mmu_gives_up(void)
{
    machine();
    m68k_write_memory_32(0x5004, 0x11111111);
    m68k_write_memory_32(0x7004, 0x22222222);
    small_table(0x10000, 0x7000);
    m68k_write_memory_32(0x2f00, 0x7fff0000);           /* invalid */
    m68k_write_memory_32(0x2f04, 0x10000);
    m68k_write_memory_32(0x2f08, 0x7fff0002);
    m68k_write_memory_32(0x2f0c, 0x10000);
    m68k_write_memory_32(0x2f10, SMALL_TC);
    m68k_write_memory_32(0x2f14, 0);
    set_reg(8, 0x2f00);
    RUN(0xf010, 0x4c00,                 /* PMOVE (A0),CRP */
        0xf028, 0x4000, 0x10,           /* PMOVE (16,A0),TC */
        0x2039, 0, 0x5004,
        0xf028, 0x4c00, 8,              /* PMOVE (8,A0),CRP: a valid one */
        0x2239, 0, 0x5004,              /* MOVE.L $5004,D1 */
        0xf028, 0x4000, 0x10,           /* on again */
        0x2439, 0, 0x5004,              /* MOVE.L $5004,D2 */
        0xf028, 0x4000, 0x14);
    TEST_ASSERT_EQUAL_HEX32(0x11111111, reg(0));
    TEST_ASSERT_EQUAL_HEX32(0x11111111, reg(1));
    TEST_ASSERT_EQUAL_HEX32(0x22222222, reg(2));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_operations_extended);
    RUN_TEST(test_operations_rounded);
    RUN_TEST(test_formats);
    RUN_TEST(test_transcendental_exact);
    RUN_TEST(test_transcendental_values);
    RUN_TEST(test_infinity_and_nan);
    RUN_TEST(test_remainder_of_infinity);
    RUN_TEST(test_compare_infinities);
    RUN_TEST(test_compare);
    RUN_TEST(test_constants);
    RUN_TEST(test_integers);
    RUN_TEST(test_packed);
    RUN_TEST(test_packed_negative);
    RUN_TEST(test_cycles);
    RUN_TEST(test_addressing_modes);
    RUN_TEST(test_control_registers);
    RUN_TEST(test_fmovem);
    RUN_TEST(test_conditions);
    RUN_TEST(test_ftrapcc_operand);
    RUN_TEST(test_fsave_frestore);
    RUN_TEST(test_fsave_68881);
    RUN_TEST(test_mmu);
    RUN_TEST(test_mmu_supervisor);
    RUN_TEST(test_mmu_transparent);
    RUN_TEST(test_mmu_gives_up);
    return UNITY_END();
}
