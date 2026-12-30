/*
 * What happens to a CON: window that opens late (AUTO) or stays after Close()
 * (WAIT): cases as a list of steps, one letter each (Task S23).
 */
#ifndef CONSTEPS_H
#define CONSTEPS_H

#include "conopen.h"

static BPTR con, second;
static struct { LONG result; UBYTE buf[64]; volatile LONG done; } r;

static void reader(void)
{
    r.result = Read(con, r.buf, 60);
    Forbid();
    r.done = 1;
}

static void waiter(void)
{
    r.result = WaitForChar(con, 1000000);
    Forbid();
    r.done = 1;
}

/* in a process of its own; gives the window time to open */
static void start(void (*what)(void))
{
    int i;

    r.done = 0;
    CreateNewProcTags(NP_Entry, (ULONG)what, NP_Name, (ULONG)"call", NP_StackSize, 8192, TAG_END);
    for (i = 0; i < 25 && !r.done && !new_window(); i++)
        Delay(1);
    Delay(5);
}

static void answer(const char *what)
{
    probe_s(what);
    if (!r.done) {
        probe_s(" waits");
        return;
    }
    probe_ch(' ');
    probe_dec(r.result);
    if (r.result > 0 && what[0] == 'R') {
        probe_s(" \"");
        r.buf[r.result] = 0;
        if (r.buf[r.result - 1] == '\n')
            r.buf[r.result - 1] = '~';
        probe_s((char *)r.buf);
        probe_ch('"');
    }
}

static struct Window *disk_info(void)
{
    struct InfoData *info = (struct InfoData *)AllocVec(sizeof(*info), MEMF_PUBLIC | MEMF_CLEAR);
    struct Window *w;

    DoPkt(((struct FileHandle *)BADDR(con))->fh_Type, ACTION_DISK_INFO, MKBADDR(info), 0, 0, 0, 0);
    w = (struct Window *)info->id_VolumeNode;
    FreeVec(info);
    return w;
}

static void step(char c)
{
    struct Window *w = new_window();

    switch (c) {
    case 'w': P_LONG("Write()", Write(con, (APTR)"x", 1)); return;
    case '0': probe_s("Write() of nothing"); Write(con, (APTR)"", 0); break;
    case 'r': start(reader); answer("Read()"); break;
    case 'p': start(waiter); answer("WaitForChar()"); break;
    case '.': Delay(5); answer("  then"); break;
    case '=': Delay(5); answer("Read() then"); break;
    case '?': probe_s("WaitForChar()"); probe_s(WaitForChar(con, 60000) ? " yes" : " no"); break;
    case 'c': probe_s("close gadget"); if (w) click_close(w); else probe_s(" is not there"); break;
    case 'b': probe_s("Ctrl-\\"); key(KEY_BACKSLASH, IEQUALIFIER_CONTROL); break;
    case 'd': probe_s("Ctrl-C, D, Escape"); key(KEY_C, IEQUALIFIER_CONTROL); key(0x22, IEQUALIFIER_CONTROL);
              key(0x45, 0); break;
    case 'a': probe_s("key a"); key(KEY_A, 0); break;
    case 'n': probe_s("Return"); key(KEY_RETURN, 0); break;
    case 'm': probe_s("SetMode(1)"); SetMode(con, 1); break;
    case 'M': probe_s("SetMode(0)"); SetMode(con, 0); break;
    case 'i': probe_s("ACTION_DISK_INFO"); probe_s(disk_info() ? "" : " knows no window"); break;
    case 'q': probe_s("IsInteractive()"); probe_s(IsInteractive(con) == DOSTRUE ? " -1" : " other"); break;
    case 's': probe_s("Seek() "); probe_dec(Seek(con, 0, OFFSET_CURRENT)); break;
    case 'f': probe_s("Flush() "); probe_dec(Flush(con)); break;
    case 'v': probe_s("moved"); if (w) MoveWindow(w, 40, 30); Delay(10); break;
    case 'z': probe_s("sized"); if (w) SizeWindow(w, -60, -20); Delay(3); break;
    case 'g': probe_s("is "); put_window(w); return;
    case '*': probe_s("Open(\"*\")"); second = Open((STRPTR)"*", MODE_OLDFILE); probe_s(second ? "" : " fails");
              if (!con) { con = second; second = 0; } break;
    case 'x': probe_s("Close() "); probe_dec(Close(con)); con = second; second = 0; Delay(3); break;
    default: return;
    }
    probe_s(new_window() ? ": window\n" : ": no window\n");
}

static void one_case(const char *name, const char *steps)
{
    struct MsgPort *old;
    struct Window *w;

    P_SECTION(name);
    note_windows();
    con = Open((STRPTR)name, MODE_NEWFILE);
    if (!con)
        return;
    old = SetConsoleTask(((struct FileHandle *)BADDR(con))->fh_Type);
    for (; *steps; steps++)
        step(*steps);
    if (con)
        step('x');
    SetConsoleTask(old);
    for (w = new_window(); w; w = NULL) {
        ActivateWindow(w);
        Delay(3);
        step('b');
    }
}

#endif
