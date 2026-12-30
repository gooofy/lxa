/*
 * Probe (Task S12j): locale.library is in memory after the start of 3.1 and has put
 * its own RawDoFmt() into exec.library.  %D and %U group the digits as the locale
 * says; reqtools.library prints the sizes of files so.  %d and %u do not.
 *
 * Left out: a negative number with zeros in front, which ends with a character of
 * the number printed before it.
 */
#include <exec/types.h>
#include <clib/exec_protos.h>
#include "probe.h"

struct Sink { UBYTE *p; ULONG n; };
extern void probe_putch(void);
__asm__(
"       .text                   \n"
"       .even                   \n"
"       .globl  _probe_putch    \n"
"_probe_putch:                  \n"
"       move.l  (a3),a0         \n"
"       move.b  d0,(a0)+        \n"
"       move.l  a0,(a3)         \n"
"       addq.l  #1,4(a3)        \n"
"       rts                     \n");

static UBYTE out[200] = {0};

static void show(const char *fmt, ULONG a, ULONG b)
{
    ULONG data[2];
    struct Sink sink;
    APTR ret;
    ULONG i;

    data[0] = a; data[1] = b;
    sink.p = out;
    sink.n = 0;
    ret = RawDoFmt((STRPTR)fmt, data, (void (*)())probe_putch, &sink);
    probe_s(fmt);
    probe_s(" -> \"");
    for (i = 0; i < sink.n && i < sizeof(out); i++)
    {
        if (out[i])
            probe_ch((char)out[i]);
        else
            probe_s("\\0");
    }
    probe_s("\", used ");
    probe_dec((LONG)((UBYTE *)ret - (UBYTE *)data));
    probe_ch('\n');
}

int main(void)
{
    static const char *const fmts[] = { "%lD", "%lU", "%ld", "%lu", "%12lD|", "%-12lD|", "%012lD|", "%.5lD|" };
    static const ULONG values[] = { 0, 999, 1000, 188272, 1234567, 4000000000UL, (ULONG)-999, (ULONG)-1000, (ULONG)-1234567 };
    int i, k;

    for (i = 0; i < (int)(sizeof(fmts) / sizeof(fmts[0])); i++)
    {
        P_SECTION(fmts[i]);
        for (k = 0; k < (int)(sizeof(values) / sizeof(values[0])); k++)
            if (fmts[i][1] != '0' || (LONG)values[k] >= 0)
                show(fmts[i], values[k], 0);
    }
    P_SECTION("words");
    show("%D %U", 0x7fff8000UL, 0);
    show("%d %u", 0x7fff8000UL, 0);
    P_SECTION("two");
    show("%lD, %lD", 5, 12345);
    show("%lD, %lD", 12345, 5);
    show("%lD, %ld", 12345, 6789);
    show("%2$lD, %1$lD", 12345, 6789);
    return 0;
}
