/*
 * Probe: two processes open and close fonts of the disk, designed and scaled
 * ones, while allocations fail all the time, which frees every closed font:
 * nobody gets one that is freed, and nothing stays behind.
 */
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <dos/dostags.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>
#include "dfprobe.h"

#define OPENERS 2
#define ROUNDS  25

/* initialised: libnix would open the library and keep it open */
struct Library *DiskfontBase = NULL;

static const UWORD g_sizes[] = { 8, 16, 11 };
#define SIZES ((WORD)(sizeof(g_sizes) / sizeof(g_sizes[0])))

static struct Task *g_main;
static ULONG g_hash[SIZES];
static volatile UWORD g_done, g_opened, g_whole;

static struct TextFont *font(WORD i)
{
    struct TextAttr ta;

    ta.ta_Name = (STRPTR)"lxprop.font";
    ta.ta_YSize = g_sizes[i];
    ta.ta_Style = 0;
    ta.ta_Flags = 0;
    return OpenDiskFont(&ta);
}

static void flush(void)
{
    APTR p = AllocMem(0x7ffffff0, MEMF_ANY);

    if (p)
        FreeMem(p, 0x7ffffff0);
}

static void opener(void)
{
    WORD n;

    for (n = 0; n < ROUNDS; n++)
    {
        WORD i = n % SIZES;
        struct TextFont *tf = font(i);
        BOOL whole = tf && tf->tf_YSize == g_sizes[i] && df_data_hash(tf, tf->tf_CharData) == g_hash[i];

        Forbid();
        g_opened += tf != NULL;
        g_whole += whole;
        Permit();
        if (tf)
            CloseFont(tf);
    }
    Forbid();
    g_done++;
    Signal(g_main, SIGBREAKF_CTRL_F);
}

int main(void)
{
    struct Node *n;
    WORD i, left = 0;

    g_main = FindTask(NULL);
    if (df_open_libs())
        return 20;
    if (!df_setup())
    {
        df_cleanup();
        df_close_libs();
        return 0;
    }
    for (i = 0; i < SIZES; i++)
    {
        struct TextFont *tf = font(i);

        if (!tf)
            return 20;
        g_hash[i] = df_data_hash(tf, tf->tf_CharData);
        CloseFont(tf);
    }
    SetSignal(0, SIGBREAKF_CTRL_F);
    for (i = 0; i < OPENERS; i++)
        if (!CreateNewProcTags(NP_Entry, (ULONG)opener, NP_StackSize, 16384, TAG_END))
            return 20;
    while (g_done < OPENERS)
        flush();
    flush();
    P_LONG("opened", g_opened);
    P_LONG("whole", g_whole);
    Forbid();
    for (n = GfxBase->TextFonts.lh_Head; n->ln_Succ; n = n->ln_Succ)
        left += df_is_lx(n->ln_Name);
    Permit();
    P_LONG("fonts left", left);
    df_cleanup();
    df_close_libs();
    return 0;
}
