/*
 * Hooks1: one C function behind two hooks, called by CallHookPkt().
 *
 * HookEntry() of amiga.lib takes the arguments from the registers and calls h_SubEntry with
 * them, as C does.  Returns 10 if something does not arrive.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <utility/hooks.h>

#include <clib/alib_protos.h>
#include <clib/exec_protos.h>
#include <clib/utility_protos.h>

#include "../check.h"

struct Library *UtilityBase;

struct account { const char *owner; LONG money; };

/* hook: whose percentage; object: the account; message: the sum */
static ULONG pay_in(struct Hook *hook, struct account *account, LONG *sum)
{
    LONG fee = *sum * (LONG)hook->h_Data / 100;

    printf("%ld for %s\n", (long)*sum, account->owner);
    account->money += *sum - fee;
    *sum = 0;
    return fee;
}

static void pay(struct Hook *hook, struct account *account, LONG sum, LONG fee)
{
    LONG had = account->money, message = sum;

    check("what CallHookPkt() returns", CallHookPkt(hook, account, &message), fee);
    check("the object", account->money - had, sum - fee);
    check("the message", message, 0);
}

int main(void)
{
    struct Hook free = { .h_Entry = (ULONG (*)())HookEntry, .h_SubEntry = (ULONG (*)())pay_in, .h_Data = (APTR)0 };
    struct Hook greedy = { .h_Entry = (ULONG (*)())HookEntry, .h_SubEntry = (ULONG (*)())pay_in, .h_Data = (APTR)30 };
    struct account anna = { "Anna", 100 }, ben = { "Ben", 0 };

    UtilityBase = OpenLibrary((STRPTR)"utility.library", 37);
    if (!UtilityBase)
        return 20;
    pay(&free, &anna, 50, 0);
    pay(&greedy, &anna, 200, 60);
    pay(&greedy, &ben, 1000, 300);
    CloseLibrary(UtilityBase);
    return g_rc;
}
