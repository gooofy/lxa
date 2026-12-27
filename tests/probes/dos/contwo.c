/*
 * Probe (Phase 282): two processes read the same CON: window.  Who gets what
 * is typed; does one read end the other?
 */
#include "conkeys.h"

static BPTR con;
static volatile LONG readers;
static struct { LONG result, err; UBYTE buf[16]; volatile LONG done; } r[2];

static void reader(int i)
{
    r[i].result = Read(con, r[i].buf, i ? 8 : 4);
    r[i].err = r[i].result < 0 ? IoErr() : 0;
    Forbid();
    r[i].done = 1;
    readers--;
}

static void first(void)  { reader(0); }
static void second(void) { reader(1); }

static void start(void)
{
    r[0].done = r[1].done = 0;
    readers = 2;
    CreateNewProcTags(NP_Entry, (ULONG)first, NP_Name, (ULONG)"first", NP_StackSize, 8192, TAG_END);
    Delay(10);
    CreateNewProcTags(NP_Entry, (ULONG)second, NP_Name, (ULONG)"second", NP_StackSize, 8192, TAG_END);
    Delay(10);
}

static void show(const char *what)
{
    static const char *name[] = { "  first", "  second" };
    int i;

    Delay(5);
    probe_s(what);
    probe_ch('\n');
    for (i = 0; i < 2; i++) {
        probe_s(name[i]);
        if (!r[i].done) {
            probe_s(" waits\n");
            continue;
        }
        probe_ch(' ');
        probe_dec(r[i].result);
        probe_ch(':');
        show_bytes(r[i].buf, r[i].result);
    }
}

static void end(void)
{
    while (readers) {
        type_key(KEY_C, 1, 0, 0);
        type_key(KEY_RETURN, 1, 0, 0);
        Delay(5);
    }
    read_all("left", con, 1000);
}

int main(void)
{
    con = Open((STRPTR)"CON:0/20/500/100/contwo", MODE_OLDFILE);
    if (!con)
        return 20;
    P_SECTION("cooked");
    start();
    show("both read");
    type_key(KEY_A, 1, 0, 0);
    type_key(KEY_RETURN, 1, 0, 0);
    show("a line");
    type_key(KEY_B, 1, 0, 0);
    type_key(KEY_RETURN, 1, 0, 0);
    show("another line");
    end();
    P_SECTION("raw");
    SetMode(con, 1);
    start();
    show("both read");
    type_key(KEY_A, 1, 0, 0);
    show("a key");
    type_key(KEY_B, 1, 0, 0);
    show("another key");
    end();
    Close(con);
    return 0;
}
