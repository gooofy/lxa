/*
 * Probe (Phase 281): a console unit does its work outside of interrupts.
 * AllocMem(), FreeMem(), Wait() and ObtainSemaphore() count the calls that
 * come on the supervisor stack while a read is pending, keys arrive, the
 * window is damaged, sized and activated.
 */
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <hardware/intbits.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <clib/dos_protos.h>
#include "conmap.h"
#include <inline/dos.h>

extern struct DosLibrary *DOSBase;
extern struct ExecBase *SysBase;

APTR stack_low, stack_high;
APTR old_AllocMem, old_FreeMem, old_Wait, old_ObtainSemaphore;
volatile ULONG calls_AllocMem, calls_FreeMem, calls_Wait, calls_ObtainSemaphore;

#define PATCH(fn)                                   \
    extern void patch_##fn(void);                   \
    __asm("        .text\n"                         \
          "        .even\n"                         \
          "_patch_" #fn ":\n"                       \
          "        cmp.l   _stack_low,sp\n"         \
          "        blo     1f\n"                    \
          "        cmp.l   _stack_high,sp\n"        \
          "        bhi     1f\n"                    \
          "        addq.l  #1,_calls_" #fn "\n"     \
          "1:      move.l  _old_" #fn ",-(sp)\n"    \
          "        rts\n")

PATCH(AllocMem);
PATCH(FreeMem);
PATCH(Wait);
PATCH(ObtainSemaphore);

static struct IOStdReq *input, *rd;
static char got[64];

static void key(UWORD code)
{
    struct InputEvent ie = { 0 };

    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_Code = code;
    input->io_Command = IND_WRITEEVENT;
    input->io_Data = &ie;
    input->io_Length = sizeof(ie);
    DoIO((struct IORequest *)input);
    ie.ie_Code = code | IECODE_UP_PREFIX;
    DoIO((struct IORequest *)input);
}

static void run(const char *name, ULONG refresh)
{
    struct Window *top;
    LONG n = 0;
    int i;

    P_SECTION(name);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60,
                       WA_Title, (ULONG)"C", WA_SizeGadget, TRUE, WA_MinWidth, 60, WA_MinHeight, 40,
                       WA_MaxWidth, 300, WA_MaxHeight, 150, refresh, TRUE, WA_Activate, TRUE, TAG_END);
    if (!w)
        return;
    Delay(10);
    if (!con_open())
        return;
    con("\n\n\n\n\n\n\n\nHE");
    *rd = *io;
    rd->io_Message.mn_ReplyPort = CreateMsgPort();

    calls_AllocMem = calls_FreeMem = calls_Wait = calls_ObtainSemaphore = 0;
    for (i = 0; i < 12; i++) {
        rd->io_Command = CMD_READ;
        rd->io_Data = got;
        rd->io_Length = 1;
        SendIO((struct IORequest *)rd);
        SizeWindow(w, i & 1 ? 40 : -40, i & 1 ? 8 : -8);
        Delay(3);
        if (i % 4 == 0) {
            top = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 30, WA_Width, 80, WA_Height, 40,
                                 WA_Activate, TRUE, TAG_END);
            Delay(3);
            CloseWindow(top);
            ActivateWindow(w);
            Delay(5);
        }
        key(i % 3 == 2 ? 0x44 : 0x20);      /* Return, a */
        WaitIO((struct IORequest *)rd);
        n += rd->io_Actual;
    }
    ps_kv("characters read", n);
    probe_ch('\n');
    probe_s("calls in interrupts:");
    ps_kv("AllocMem", calls_AllocMem);
    ps_kv("FreeMem", calls_FreeMem);
    ps_kv("Wait", calls_Wait);
    ps_kv("ObtainSemaphore", calls_ObtainSemaphore);
    probe_ch('\n');
    DeleteMsgPort(rd->io_Message.mn_ReplyPort);
    con_close();
    CloseWindow(w);
}

/* makes sure that a call from an interrupt is counted */
static ULONG server(void)
{
    static ULONG done;

    if (!done) {
        done = 1;
        FreeMem(NULL, 0);
    }
    return 0;
}

int main(void)
{
    struct Library *exec = (struct Library *)SysBase;
    struct Interrupt vb = { { NULL, NULL, NT_INTERRUPT, 0, (char *)"probe" }, NULL, (void (*)())server };
    APTR sp;

    if (!cm_init())
        return 20;
    input = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    rd = (struct IOStdReq *)CreateIORequest(CreateMsgPort(), sizeof(struct IOStdReq));
    if (OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)input, 0))
        return 20;
    sp = SuperState();
    if (sp)
        UserState(sp);
    stack_low = (UBYTE *)sp - 4096;
    stack_high = (UBYTE *)sp + 64;
    Forbid();
    old_AllocMem = SetFunction(exec, -198, (APTR)patch_AllocMem);
    old_FreeMem = SetFunction(exec, -210, (APTR)patch_FreeMem);
    old_Wait = SetFunction(exec, -318, (APTR)patch_Wait);
    old_ObtainSemaphore = SetFunction(exec, -564, (APTR)patch_ObtainSemaphore);
    Permit();

    calls_FreeMem = 0;
    AddIntServer(INTB_VERTB, &vb);
    Delay(3);
    RemIntServer(INTB_VERTB, &vb);
    probe_s("a call in an interrupt counts:");
    ps_kv("FreeMem", calls_FreeMem);
    probe_ch('\n');

    run("smart refresh", WA_SmartRefresh);
    run("simple refresh", WA_SimpleRefresh);

    Forbid();
    SetFunction(exec, -198, old_AllocMem);
    SetFunction(exec, -210, old_FreeMem);
    SetFunction(exec, -318, old_Wait);
    SetFunction(exec, -564, old_ObtainSemaphore);
    Permit();
    Delay(10);
    CloseDevice((struct IORequest *)input);
    cm_exit();
    return 0;
}
