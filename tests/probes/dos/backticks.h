/*
 * backticks.h - run lines by System() and show what they do; for the probes
 * dos/backticks and dos/backtickfiles, which define ME, "SYS:<the probe> ".
 */
#define OUTFILE "T:backticks.out"
#define SCRIPT  "T:backticks.script"

static void show_output(void)
{
    static char buf[2000];
    BPTR f = Open((STRPTR)OUTFILE, MODE_OLDFILE);
    LONG n = f ? Read(f, buf, sizeof(buf)) : 0, i;

    for (i = 0; i < n; i++) {
        if (!i || buf[i - 1] == '\n')
            probe_s("    | ");
        probe_ch(buf[i]);
    }
    if (n > 0 && buf[n - 1] != '\n')
        probe_s("(no newline)\n");
    if (f)
        Close(f);
    DeleteFile((STRPTR)OUTFILE);
}

static void show_lines(const char *how, const char *s)
{
    probe_s(how);
    probe_s(" \"");
    for (; *s; s++)
        if (*s == '\n')
            probe_s("\\n");
        else if (!strncmp(s, ME, sizeof(ME) - 1)) {
            probe_s("ME ");
            s += sizeof(ME) - 2;
        } else
            probe_ch(*s);
    probe_s("\"\n");
}

static void run(const char *how, const char *shown, const char *line)
{
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE), out = Open((STRPTR)OUTFILE, MODE_NEWFILE);
    LONG rc, err;

    show_lines(how, shown);
    SetIoErr(0);
    rc = SystemTags((STRPTR)line, SYS_Input, in, SYS_Output, out, TAG_END);
    err = IoErr();
    P_LONG("  result", rc);
    P_LONG("  IoErr", err);
    Close(in);
    Close(out);
    show_output();
}

static void write_file(const char *name, const char *text)
{
    BPTR f = Open((STRPTR)name, MODE_NEWFILE);

    if (f) {
        Write(f, (APTR)text, strlen(text));
        Close(f);
    }
}
