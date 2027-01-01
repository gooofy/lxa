/*
 * Probe: amiga.lib CallHookA(), CallHook(), HookEntry(), and CallHookPkt() of
 * utility.library with a HookEntry() hook: arguments, result, registers.
 */
#include <utility/hooks.h>
#include <clib/utility_protos.h>
#include <inline/utility.h>
#include "alibprobe.h"

struct UtilityBase *UtilityBase = NULL;

/* an entry in assembler: notes A0, A2 and A1 and destroys what a hook may */
extern ULONG raw_entry();
extern ULONG got[3];
__asm__("       .text\n"
        "       .even\n"
        "       .globl  _raw_entry\n"
        "_raw_entry:\n"
        "       move.l  a0,_got\n"
        "       move.l  a2,_got+4\n"
        "       move.l  a1,_got+8\n"
        "       moveq   #-1,d1\n"
        "       move.l  d1,a0\n"
        "       move.l  d1,a1\n"
        "       move.l  #0x12345678,d0\n"
        "       rts\n"
        "       .globl  _got\n"
        "_got:  .long   0,0,0\n");

static struct Hook *c_hook;
static APTR c_object;
static ULONG *c_message, c_words[4];

static ULONG c_entry(struct Hook *hook, APTR object, ULONG *message)
{
    c_hook = hook;
    c_object = object;
    c_message = message;
    if (message) {
        c_words[0] = message[0];
        c_words[1] = message[1];
        c_words[2] = message[2];
    }
    return 0x87654321;
}

int main(void)
{
    static struct Hook raw = {{NULL, NULL}, raw_entry, NULL, NULL};
    static struct Hook high = {{NULL, NULL}, (ULONG (*)())HookEntry, (ULONG (*)())c_entry, NULL};
    static ULONG message[3] = {11, 22, 33};
    ULONG object;

    UtilityBase = (struct UtilityBase *)OpenLibrary((STRPTR)"utility.library", 37);     /* libnix divides with it */
    P_SECTION("CallHookA");
    P_HEX("result", kept_call((APTR)CallHookA, (ULONG)&raw, (ULONG)&object, (ULONG)message, 0));
    kept("CallHookA");
    P_BOOL("A0 is the hook", got[0] == (ULONG)&raw);
    P_BOOL("A2 is the object", got[1] == (ULONG)&object);
    P_BOOL("A1 is the message", got[2] == (ULONG)message);
    P_HEX("without object and message", CallHookA(&raw, NULL, NULL));
    P_BOOL("A2 and A1 are 0", !got[1] && !got[2]);

    P_SECTION("CallHook");
    P_HEX("result", kept_call((APTR)CallHook, (ULONG)&raw, (ULONG)&object, 44, 55));
    kept("CallHook");
    P_BOOL("A0 is the hook", got[0] == (ULONG)&raw);
    P_BOOL("A2 is the object", got[1] == (ULONG)&object);

    P_SECTION("CallHook with HookEntry");
    P_HEX("result", kept_call((APTR)CallHook, (ULONG)&high, (ULONG)&object, 44, 55));
    kept("CallHook with HookEntry");
    P_BOOL("the hook", c_hook == &high);
    P_BOOL("the object", c_object == &object);
    P_LONG("first of the message", c_words[0]);
    P_LONG("second", c_words[1]);
    P_HEX("with three", CallHook(&high, NULL, 66, 77, 88));
    P_LONG("first of the message", c_words[0]);
    P_LONG("second", c_words[1]);
    P_LONG("third", c_words[2]);

    P_SECTION("CallHookPkt with HookEntry");
    P_HEX("result", CallHookPkt(&high, &object, message));
    P_BOOL("the hook", c_hook == &high);
    P_BOOL("the object", c_object == &object);
    P_BOOL("the message", c_message == message);
    CloseLibrary((struct Library *)UtilityBase);
    return 0;
}
