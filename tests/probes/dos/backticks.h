/*
 * backticks.h - run lines by System() and show what they do; for the probes
 * dos/backticks, dos/backtickfiles, dos/shellredirect and dos/shellalias, which define
 * ME, "SYS:<the probe> ", and DRAWER when they show files.
 */
#ifndef OUTFILE
#define OUTFILE "T:backticks.out"
#endif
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

#ifdef DRAWER
/* the files that a line made or changed in DRAWER, in the order of their names; gone afterwards */
static void show_files(void)
{
    static struct FileInfoBlock __attribute__((aligned(4))) fib;
    static char buf[200];
    char name[108], path[140];

    for (;;) {
        BPTR lock = Lock((STRPTR)DRAWER, SHARED_LOCK), f;
        LONG n;

        name[0] = '\0';
        if (lock && Examine(lock, &fib))
            while (ExNext(lock, &fib))
                if (!name[0] || strcmp((char *)fib.fib_FileName, name) < 0)
                    strcpy(name, (char *)fib.fib_FileName);
        UnLock(lock);
        if (!name[0])
            return;
        strcpy(path, DRAWER "/");
        strcat(path, name);
        f = Open((STRPTR)path, MODE_OLDFILE);
        n = f ? Read(f, buf, sizeof(buf) - 1) : 0;
        if (f)
            Close(f);
        buf[n > 0 ? n : 0] = '\0';
        probe_s("  file ");
        show_lines(name, buf);
        if (!DeleteFile((STRPTR)path))
            return;
    }
}
#endif
