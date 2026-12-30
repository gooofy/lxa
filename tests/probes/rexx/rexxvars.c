/*
 * Probe (Task S12j): neither the process of the REXX port nor an ARexx program gets
 * the variables and aliases of the shell that started RexxMast, so they do not
 * change what "address command" runs.
 */
#include "rexxprobe.h"
#include <dos/var.h>
#include <dos/dosextens.h>

#define OUTFILE "T:rexxvars.out"

static BOOL str_eq_n(const char *a, const char *b, LONG n)
{
    while (n && *a++ == *b++)
        n--;
    return n == 0;
}

/* the shell's variable "process" has its number, which depends on what else runs */
static void hide_number(void)
{
    static char buf[256];
    BPTR fh = Open((STRPTR)OUTFILE, MODE_OLDFILE);
    LONG n = Read(fh, buf, sizeof(buf)), i, j;
    for (i = 0; i + 8 < n; i++)
        if (str_eq_n(buf + i, "process ", 8))
            for (j = i + 8; j < n && buf[j] != '\n'; j++)
                if (buf[j] != ' ')
                    buf[j] = '#';
    Seek(fh, 0, OFFSET_BEGINNING);
    Write(fh, buf, n > 0 ? n : 0);
    Close(fh);
}

static void rx(const char *cmd)
{
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    BPTR out = Open((STRPTR)OUTFILE, MODE_NEWFILE);
    LONG rc = SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, out, TAG_DONE);
    Close(in); Close(out);
    probe_s(cmd); probe_s(": rc="); probe_dec(rc); probe_ch('\n');
    hide_number();
    P_FILE("  out", OUTFILE);
    DeleteFile((STRPTR)OUTFILE);
}

static void vars(const char *what, struct Task *t)
{
    struct LocalVar *v;
    probe_s(what); probe_s(":");
    if (!t) { probe_s(" no process\n"); return; }
    for (v = (struct LocalVar *)((struct Process *)t)->pr_LocalVars.mlh_Head; v && v->lv_Node.ln_Succ; v = (struct LocalVar *)v->lv_Node.ln_Succ)
        { probe_ch(' '); probe_s(v->lv_Node.ln_Name); }
    probe_ch('\n');
}

static void script(const char *t)
{
    probe_s("-- "); probe_s(t);
    write_file("T:rexxvars.rexx", t);
    rx("SYS:Rexxc/RX T:rexxvars.rexx");
}

int main(void)
{
    struct MsgPort *p;
    SetVar("number", "42", -1, GVF_LOCAL_ONLY);
    SetVar("say2", "Echo alias", -1, GVF_LOCAL_ONLY | LV_ALIAS);
    RexxSysBase = (struct RxsLib *)OpenLibrary((STRPTR)"rexxsyslib.library", 0);
    if (!RexxSysBase || !start_rexxmast()) { probe_s("no ARexx\n"); return 20; }
    Forbid(); p = FindPort("REXX"); Permit();
    vars("RexxMast", p ? (struct Task *)p->mp_SigTask : NULL);
    SetVar("late", "43", -1, GVF_LOCAL_ONLY);
    script("/* */\naddress command 'Echo \"number [$number]\"'\n");
    script("/* */\naddress command 'Echo \"late [$late]\"'\n");
    script("/* */\ntrace off\naddress command 'say2'\n");
    script("/* */\naddress command 'Set'\n");
    script("/* */\naddress command 'Set number 9'\naddress command 'Echo \"number [$number]\"'\n");
    stop_rexxmast();
    /* started without Run: the shell still has its variables afterwards */
    write_file("T:rexxvars.stop", "Wait 2\nSYS:Rexxc/RXC\n");
    write_file("T:rexxvars.start", "Set keep 5\nRun >NIL: Execute T:rexxvars.stop\n"
                                   "SYS:System/RexxMast >NIL:\nEcho \"keep $keep\"\nsay2\n");
    rx("Execute T:rexxvars.start");
    wait_port("REXX", FALSE);
    Delay(25);
    DeleteFile("T:rexxvars.start");
    DeleteFile("T:rexxvars.stop");
    DeleteFile("T:rexxvars.rexx");
    CloseLibrary((struct Library *)RexxSysBase);
    return 0;
}
