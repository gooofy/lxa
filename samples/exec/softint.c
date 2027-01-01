/*
 * SoftInt: software interrupts, made with Cause().
 *
 * Returns 10 if one does not run when it should, or not as often.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <exec/interrupts.h>

#include <clib/exec_protos.h>

#include "../check.h"

static volatile char g_log[8];
static volatile int g_runs;

/* its data is the letter that it writes */
static void handler(register const char *letter __asm("a1"))
{
    if (g_runs < (int)sizeof(g_log) - 1)
        g_log[g_runs++] = *letter;
}

static struct Interrupt
    g_low  = { { .ln_Type = NT_INTERRUPT, .ln_Pri = -16, .ln_Name = "low" },  "l", (VOID (*)())handler },
    g_high = { { .ln_Type = NT_INTERRUPT, .ln_Pri =  16, .ln_Name = "high" }, "h", (VOID (*)())handler };

static void check_log(const char *what, const char *want)
{
    char log[sizeof(g_log)];
    int i;

    for (i = 0; i < (int)sizeof(log); i++)
    {
        log[i] = g_log[i];
        g_log[i] = 0;
    }
    g_runs = 0;
    check_text(what, log, want);
}

static BOOL waiting(const struct Interrupt *interrupt)
{
    return *(const volatile UBYTE *)&interrupt->is_Node.ln_Type == NT_SOFTINT;
}

int main(void)
{
    int runs;

    Cause(&g_low);
    runs = g_runs;
    check("runs before Cause() returns", runs, 1);
    check("type afterwards", g_low.is_Node.ln_Type, NT_INTERRUPT);
    Cause(&g_high);
    Cause(&g_high);
    Cause(&g_low);
    while (waiting(&g_low) || waiting(&g_high))
        ;                       /* still to come: this program must be there then */
    check_log("each once, one after the other", "lhhl");
    return g_rc;
}
