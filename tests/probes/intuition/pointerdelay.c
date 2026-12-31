/*
 * Probe: WA_PointerDelay.  The pointer changes with the third timer event of
 * input.device after the call, unless another pointer was set for the same window
 * before; each window has a delay of its own, also when it is not the active one.
 */
#include <exec/interrupts.h>
#include "pointer.h"

static volatile WORD g_ticks;
static struct Interrupt g_handler;

__attribute__((used)) struct InputEvent *pd_handler_c(struct InputEvent *list)
{
    struct InputEvent *ie;

    for (ie = list; ie; ie = ie->ie_NextEvent)
        if (ie->ie_Class == IECLASS_TIMER)
            g_ticks++;
    return list;
}

extern struct InputEvent *pd_handler(void);
__asm(
    "\t.text\n\t.even\n"
    "_pd_handler:\n\t"
    "movem.l d2-d7/a2-a6,-(sp)\n\t"
    "move.l a0,-(sp)\n\t"
    "jsr _pd_handler_c\n\t"
    "addq.l #4,sp\n\t"
    "movem.l (sp)+,d2-d7/a2-a6\n\t"
    "rts\n"
);

static void handler(UWORD command)
{
    g_handler.is_Node.ln_Pri = 100;
    g_handler.is_Node.ln_Name = (char *)"pointerdelay";
    g_handler.is_Code = (VOID (*)())pd_handler;
    g_ireq->io_Command = command;
    g_ireq->io_Data = &g_handler;
    DoIO((struct IORequest *)g_ireq);
}

/* two frames after a timer event */
static void begin(void)
{
    WORD t = g_ticks;

    while (g_ticks == t)
        WaitTOF();
    WaitTOF();
    WaitTOF();
    g_ticks = 0;
}

static void ticks(WORD n)
{
    while (g_ticks < n)
        WaitTOF();
    WaitTOF();
}

static const char *is(void)
{
    const char *s = shown();

    return strcmp(s, "other") ? s : "busy";
}

/* what is shown, and after how many timer events that changes */
static void changes(const char *label)
{
    const char *was = is();

    probe_s(label);
    probe_s(": ");
    probe_s(was);
    while (!strcmp(is(), was) && g_ticks < 12)
        WaitTOF();
    if (strcmp(is(), was))
    {
        probe_s(", tick ");
        probe_dec(g_ticks);
        probe_s(": ");
        probe_s(is());
    }
    probe_ch('\n');
}

static void later(struct Window *w, BOOL busy)
{
    SetWindowPointer(w, WA_BusyPointer, busy, WA_PointerDelay, TRUE, TAG_END);
}

int main(void)
{
    struct Screen *scr;
    struct Window *a, *b, *c;
    WORD i;

    if (!pointer_begin())
        return 20;
    handler(IND_ADDHANDLER);
    scr = pointer_screen(HIRES_KEY, 2);
    b = pointer_window(scr, 200, FALSE);
    a = pointer_window(scr, 0, TRUE);
    for (i = 0; i < 3; i++)
    {
        ClearPointer(a);
        begin();
        Delay(i);
        later(a, TRUE);
        changes("busy");
    }
    SetPointer(a, g_a, 16, 16, -1, 0);
    begin();
    later(a, FALSE);
    p_window("to be cleared", a);
    changes("cleared");
    p_window("cleared", a);
    SetPointer(a, g_a, 16, 16, -1, 0);
    begin();
    later(a, TRUE);
    ticks(1);
    g_ticks = 0;
    later(a, TRUE);
    changes("asked for again after a tick");

    P_SECTION("another pointer meanwhile");
    ClearPointer(a);
    begin();
    later(a, TRUE);
    ticks(1);
    SetPointer(a, g_a, 16, 16, -1, 0);
    changes("SetPointer");
    begin();
    later(a, TRUE);
    ticks(1);
    ClearPointer(a);
    changes("ClearPointer");
    SetPointer(b, g_b, 16, 16, -1, 0);
    begin();
    later(a, TRUE);
    ticks(1);
    SetPointer(b, g_c, 16, 16, -1, 0);
    changes("SetPointer of the other window");

    P_SECTION("two windows");
    ClearPointer(a);
    begin();
    later(a, TRUE);
    ActivateWindow(b);
    ticks(1);
    changes("the other one active");
    ActivateWindow(a);
    Delay(3);
    P_STR("active again", is());
    ClearPointer(a);
    begin();
    later(a, TRUE);
    later(b, TRUE);
    changes("both");
    ActivateWindow(b);
    Delay(3);
    P_STR("the other one", is());
    ClearPointer(a);
    ClearPointer(b);
    begin();
    later(a, TRUE);
    CloseWindow(a);
    changes("closed");

    P_SECTION("OpenWindowTags");
    begin();
    c = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Width, 100, WA_Height, 50, WA_Activate, TRUE,
                       WA_BusyPointer, TRUE, WA_PointerDelay, TRUE, TAG_END);
    changes("busy");
    CloseWindow(c);
    CloseWindow(b);
    CloseScreen(scr);
    handler(IND_REMHANDLER);
    pointer_end();
    return 0;
}
