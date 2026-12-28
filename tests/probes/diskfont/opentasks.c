/*
 * Probe: OpenDiskFont() of the same fonts by several processes at once, a
 * designed size and scaled ones: how many copies get into the list of fonts,
 * and that every process has a whole one.
 */
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <dos/dostags.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>
#include "dfprobe.h"

#define OPENERS 4

static const UWORD g_sizes[] = { 8, 16, 11, 22, 13 };
#define SIZES ((WORD)(sizeof(g_sizes) / sizeof(g_sizes[0])))

static struct Task *g_main;
static struct TextFont *g_fonts[OPENERS][SIZES];
static volatile UWORD g_next, g_done;

static void opener(void)
{
    WORD me, i;

    Forbid();
    me = g_next++;
    Permit();
    for (i = 0; i < SIZES; i++)
    {
        struct TextAttr ta;

        ta.ta_Name = (STRPTR)"lxprop.font";
        ta.ta_YSize = g_sizes[i];
        ta.ta_Style = 0;
        ta.ta_Flags = 0;
        g_fonts[me][i] = OpenDiskFont(&ta);
    }
    Forbid();
    g_done++;
    Signal(g_main, SIGBREAKF_CTRL_F);
}

int main(void)
{
    struct Node *n;
    WORD i, k;

    g_main = FindTask(NULL);
    if (df_open_libs())
        return 20;
    if (!df_setup())
    {
        df_cleanup();
        df_close_libs();
        return 0;
    }
    SetSignal(0, SIGBREAKF_CTRL_F);
    Forbid();
    for (i = 0; i < OPENERS; i++)
        if (!CreateNewProcTags(NP_Entry, (ULONG)opener, NP_StackSize, 16384, TAG_END))
            return 20;
    Permit();
    while (g_done < OPENERS)
        Wait(SIGBREAKF_CTRL_F);

    for (i = 0; i < SIZES; i++)
    {
        WORD copies = 0, users = 0, whole = 0;

        Forbid();
        for (n = GfxBase->TextFonts.lh_Head; n->ln_Succ; n = n->ln_Succ)
        {
            struct TextFont *tf = (struct TextFont *)n;

            if (n->ln_Name && !strcmp(n->ln_Name, "lxprop.font") && tf->tf_YSize == g_sizes[i])
            {
                copies++;
                users += tf->tf_Accessors;
            }
        }
        Permit();
        for (k = 0; k < OPENERS; k++)
            if (g_fonts[k][i] && g_fonts[k][i]->tf_YSize == g_sizes[i] &&
                df_data_hash(g_fonts[k][i], g_fonts[k][i]->tf_CharData) ==
                df_data_hash(g_fonts[0][i], g_fonts[0][i]->tf_CharData))
                whole++;
        probe_s("size ");
        probe_dec(g_sizes[i]);
        probe_s(": copies ");
        probe_dec(copies);
        probe_s(", users ");
        probe_dec(users);
        probe_s(", whole ");
        probe_dec(whole);
        probe_ch('\n');
    }
    for (i = 0; i < SIZES; i++)
        for (k = 0; k < OPENERS; k++)
            if (g_fonts[k][i])
                CloseFont(g_fonts[k][i]);
    df_cleanup();
    df_close_libs();
    return 0;
}
