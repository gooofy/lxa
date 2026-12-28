/*
 * Probe: diskfont.library's own life, and what becomes of the fonts it loaded
 * when it is expunged (a failing allocation, RemLibrary()): open and closed
 * ones, loaded, scaled and those of a program, with the library open and
 * closed, and fonts an earlier copy of the library left behind.
 */
#include <exec/execbase.h>
#include <exec/libraries.h>
#include "dfprobe.h"

/* initialised: libnix would open the library and keep it open */
struct Library *DiskfontBase = NULL;

static struct Library *find(void)
{
    struct Library *l;

    Forbid();
    l = (struct Library *)FindName(&SysBase->LibList, (STRPTR)"diskfont.library");
    Permit();
    return l;
}

/* RemLibrary() returns D0 although its prototype says VOID */
static ULONG remlibrary(struct Library *lib)
{
    register ULONG d0 __asm("d0");
    register struct Library *a1 __asm("a1") = lib;
    register struct ExecBase *a6 __asm("a6") = SysBase;
    __asm volatile("jsr -402(a6)" : "=r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory");
    return d0;
}

static void flush(void)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

/* the library, and the probe's fonts in the list, by name and size (the order
 * of the list is graphics.library's) */
static void state(const char *what)
{
    struct { char name[16]; UWORD size, acc; } f[12], t;
    struct Node *n;
    WORD i, j, k = 0;

    Forbid();
    for (n = GfxBase->TextFonts.lh_Head; n->ln_Succ && k < 12; n = n->ln_Succ)
    {
        struct TextFont *tf = (struct TextFont *)n;

        if (!df_is_lx(n->ln_Name))
            continue;
        for (i = 0; i < 15 && n->ln_Name[i]; i++)
            f[k].name[i] = n->ln_Name[i];
        f[k].name[i] = 0;
        f[k].size = tf->tf_YSize;
        f[k++].acc = tf->tf_Accessors;
    }
    Permit();
    for (i = 1; i < k; i++)
        for (j = i; j > 0 && (strcmp(f[j - 1].name, f[j].name) > 0 ||
                              (!strcmp(f[j - 1].name, f[j].name) && f[j - 1].size > f[j].size)); j--)
        {
            t = f[j];
            f[j] = f[j - 1];
            f[j - 1] = t;
        }
    probe_s(what);
    probe_s(find() ? ": library," : ": no library,");
    for (i = 0; i < k; i++)
    {
        probe_ch(' ');
        probe_s(f[i].name);
        probe_ch(' ');
        probe_dec(f[i].size);
        probe_s(" open ");
        probe_dec(f[i].acc);
        probe_ch(';');
    }
    probe_s(k ? "\n" : " no fonts\n");
}

static struct TextFont *font(const char *name, UWORD size)
{
    struct TextAttr ta;

    ta.ta_Name = (STRPTR)name;
    ta.ta_YSize = size;
    ta.ta_Style = 0;
    ta.ta_Flags = 0;
    return OpenDiskFont(&ta);
}

static BOOL lib_open(void)
{
    DiskfontBase = OpenLibrary((STRPTR)"diskfont.library", 36);
    return DiskfontBase != NULL;
}

/* a font is closed while no memory is free: does an allocation that needs it get it? */
static void memory_of_a_font(void)
{
    struct Chunk { struct Chunk *next; ULONG size; } *all = NULL, *c;
    struct TextFont *tf = font("lxprop.font", 120);
    ULONG size;
    APTR p;

    P_LONG("a large font", tf ? tf->tf_YSize : 0);
    if (!tf)
        return;
    size = (ULONG)tf->tf_Modulo * tf->tf_YSize;
    Forbid();
    for (;;)
    {
        ULONG largest = AvailMem(MEMF_ANY | MEMF_LARGEST) & ~7UL;

        if (largest < size || !(c = AllocMem(largest, MEMF_ANY | MEMF_NO_EXPUNGE)))
            break;
        c->next = all;
        c->size = largest;
        all = c;
    }
    p = AllocMem(size, MEMF_ANY);
    if (p)
        FreeMem(p, size);
    CloseFont(tf);
    tf = p;
    p = AllocMem(size, MEMF_ANY);
    if (p)
        FreeMem(p, size);
    while ((c = all) != NULL)
    {
        all = c->next;
        FreeMem(c, c->size);
    }
    Permit();
    P_NULL("allocation of its size while it is open", tf);
    P_NULL("closed", p);
}

static struct DiskFontHeader g_own[3];

int main(void)
{
    static const char *const names[] = { "lxown1.font", "lxown2.font", "lxown3.font" };
    struct TextFont *f8, *f16, *t;
    struct Library *old;
    ULONG before, h8, h16;
    UWORD v;
    WORD i;

    if (df_open_libs())
        return 20;
    if (!df_setup())
    {
        df_cleanup();
        df_close_libs();
        return 0;
    }

    P_SECTION("no fonts of its own");
    CloseLibrary(DiskfontBase);
    P_BOOL("in memory when closed", find() != NULL);
    flush();
    state("after a failed allocation");
    /* 40 fails on 3.1, whose library is V39; lxa's is newer */
    for (v = 36; v <= 39; v++)
    {
        struct Library *l = OpenLibrary((STRPTR)"diskfont.library", v);

        probe_s("version ");
        probe_dec(v);
        P_BOOL("", l != NULL);
        if (l)
            CloseLibrary(l);
    }
    flush();
    before = AvailMem(MEMF_ANY);
    if (!lib_open())
        return 20;
    CloseLibrary(DiskfontBase);
    P_BOOL("RemLibrary when closed returns non-zero", remlibrary(DiskfontBase) != 0);
    state("then");
    P_BOOL("all its memory is free", AvailMem(MEMF_ANY) >= before);

    P_SECTION("fonts, library open");
    lib_open();
    f8 = font("lxprop.font", 8);
    CloseFont(font("lxprop.font", 11));
    f16 = font("lxprop.font", 16);
    CloseFont(font("lxprop.font", 22));
    if (!f8 || !f16)
        return 20;
    h8 = df_data_hash(f8, f8->tf_CharData);
    h16 = df_data_hash(f16, f16->tf_CharData);
    state("opened");
    flush();
    state("after a failed allocation");
    CloseFont(font("lxprop.font", 11));
    CloseFont(font("lxprop.font", 22));
    state("opened again");

    P_SECTION("open fonts, library closed");
    CloseLibrary(DiskfontBase);
    state("closed");
    flush();
    state("after a failed allocation");
    P_BOOL("8 is whole", df_data_hash(f8, f8->tf_CharData) == h8 && f8->tf_YSize == 8);
    P_BOOL("16 is whole", df_data_hash(f16, f16->tf_CharData) == h16 && f16->tf_YSize == 16);
    old = find();
    if (old)
    {
        P_BOOL("RemLibrary returns non-zero", remlibrary(old) != 0);
        state("after RemLibrary");
    }
    lib_open();
    t = font("lxprop.font", 8);
    P_BOOL("opened again: the same font", t == f8);
    CloseFont(t);
    CloseLibrary(DiskfontBase);

    P_SECTION("one closed");
    CloseFont(f16);
    flush();
    state("after a failed allocation");
    P_SECTION("all closed");
    CloseFont(f8);
    state("closed");
    flush();
    state("after a failed allocation");
    flush();
    state("after another");
    P_BOOL("all memory is free", AvailMem(MEMF_ANY) >= before);

    P_SECTION("RemLibrary while it is open");
    lib_open();
    f8 = font("lxprop.font", 8);
    CloseFont(font("lxprop.font", 11));
    P_BOOL("RemLibrary returns non-zero", remlibrary(DiskfontBase) != 0);
    state("then");
    P_BOOL("LIBF_DELEXP", DiskfontBase->lib_Flags & LIBF_DELEXP);
    P_LONG("lib_OpenCnt", DiskfontBase->lib_OpenCnt);
    CloseLibrary(DiskfontBase);
    state("library closed");
    CloseFont(f8);
    state("font closed");
    lib_open();
    CloseLibrary(DiskfontBase);
    state("library opened and closed");
    flush();
    state("after a failed allocation");
    P_BOOL("all memory is free", AvailMem(MEMF_ANY) >= before);

    lib_open();
    flush();
    CloseLibrary(DiskfontBase);
    state("allocation failed while it was open, then closed");
    lib_open();
    remlibrary(DiskfontBase);
    lib_open();
    CloseLibrary(DiskfontBase);
    state("RemLibrary, opened a second time, closed once");
    CloseLibrary(DiskfontBase);
    state("closed twice");
    flush();
    lib_open();
    CloseFont(font("lxprop.font", 11));
    CloseLibrary(DiskfontBase);
    state("closed font, library closed");
    remlibrary(DiskfontBase);
    state("RemLibrary");

    P_SECTION("memory");
    lib_open();
    memory_of_a_font();
    CloseLibrary(DiskfontBase);
    state("closed");

    P_SECTION("fonts of a program");
    lib_open();
    f8 = font("lxprop.font", 8);
    for (i = 0; i < 3; i++)
    {
        /* 1: marked as a disk font, 2: with an extension, too, 3: not marked */
        g_own[i].dfh_FileID = DFH_ID;
        g_own[i].dfh_TF = *f8;
        g_own[i].dfh_TF.tf_Extension = NULL;
        g_own[i].dfh_TF.tf_Message.mn_Node.ln_Name = (char *)names[i];
        g_own[i].dfh_TF.tf_Flags = i < 2 ? FPF_DISKFONT | FPF_DESIGNED : FPF_DESIGNED;
        if (i == 1)
            ExtendFont(&g_own[i].dfh_TF, NULL);
        AddFont(&g_own[i].dfh_TF);
    }
    CloseFont(f8);
    CloseLibrary(DiskfontBase);
    state("added");
    flush();
    state("after a failed allocation");
    for (i = 0; i < 3; i++)
        if (!(g_own[i].dfh_TF.tf_Flags & FPF_REMOVED))
            RemFont(&g_own[i].dfh_TF);
    state("removed");
    flush();
    P_BOOL("all memory is free", AvailMem(MEMF_ANY) >= before);

    lib_open();
    df_cleanup();
    df_close_libs();
    return 0;
}
