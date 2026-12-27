/*
 * Probe: which font OpenDiskFont() scales when some sizes are in memory only,
 * as topaz 8 and 9 are in the ROM and topaz 11 on the disk (PageStream 2 opens
 * topaz 5).  The disk has the sizes 6, 8, 11 and 15 of each font, told apart by
 * their first characters 33 to 36 (dfprobe.h); the memory font's is 40.
 */
#include "dfprobe.h"

struct variant {
    const char *name;
    UWORD size;                 /* of the memory font */
    UBYTE flags;
    UBYTE files;                /* 0: no contents file, 1: without entries, 2: the four sizes */
};

static const struct variant g_variants[] = {
    { "lxma.font", 9, FPF_ROMFONT | FPF_DESIGNED, 2 },
    { "lxmb.font", 9, FPF_DISKFONT | FPF_DESIGNED, 2 },
    { "lxmc.font", 9, FPF_ROMFONT, 2 },
    { "lxmd.font", 8, FPF_ROMFONT | FPF_DESIGNED, 2 },
    { "lxme.font", 9, FPF_ROMFONT | FPF_DESIGNED, 1 },
    { "lxmf.font", 9, FPF_ROMFONT | FPF_DESIGNED, 0 },
    { "lxmg.font", 6, FPF_ROMFONT | FPF_DESIGNED, 2 },
    { "lxmh.font", 9, FPF_DISKFONT, 2 },
    { "lxmi.font", 9, 0, 2 },
    { "lxmj.font", 9, FPF_DISKFONT, 1 },
};
#define VARIANTS ((WORD)(sizeof(g_variants) / sizeof(g_variants[0])))

static struct TextFont g_memory[VARIANTS];

int main(void)
{
    struct TextAttr ta = { (STRPTR)"lxfixed.font", 10, 0, 0 };
    struct TextFont *fixed, *font;
    static const UBYTE sizes[] = {1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 30};
    WORD i, k;

    if (df_open_libs())
        return 20;
    if (!df_setup())
    {
        df_cleanup();
        df_close_libs();
        return 0;
    }
    fixed = OpenDiskFont(&ta);
    if (!fixed)
        return 20;
    for (i = 0; i < VARIANTS; i++)
    {
        const struct variant *v = &g_variants[i];

        if (v->files)
            df_write_contents(v->name, FCH_ID, df_sel_e, v->files == 2 ? 4 : 0);
        g_memory[i] = *fixed;
        g_memory[i].tf_Message.mn_Node.ln_Name = (char *)v->name;
        g_memory[i].tf_Extension = NULL;
        g_memory[i].tf_YSize = v->size;
        g_memory[i].tf_Baseline = v->size - 3;
        g_memory[i].tf_Style = 0;
        g_memory[i].tf_Flags = v->flags;
        g_memory[i].tf_LoChar = 40;
        g_memory[i].tf_HiChar = 90;
        g_memory[i].tf_Accessors = 0;
        AddFont(&g_memory[i]);
        probe_s("memory "); probe_dec(v->size);
        probe_s(" flags "); probe_hex(v->flags, 2);
        probe_s(v->files == 2 ? ", disk 6 8 11 15" : v->files ? ", contents file without entries" : ", no contents file");
        probe_s(" (size: first character, size, width)\n ");
        ta.ta_Name = (STRPTR)v->name;
        for (k = 0; k < (WORD)sizeof(sizes); k++)
        {
            ta.ta_YSize = sizes[k];
            font = OpenDiskFont(&ta);
            probe_ch(' '); probe_dec(sizes[k]); probe_ch(':');
            if (font)
            {
                probe_dec(font->tf_LoChar); probe_ch(','); probe_dec(font->tf_YSize); probe_ch(','); probe_dec(font->tf_XSize);
            }
            else
                probe_ch('-');
        }
        probe_ch('\n');
        ta.ta_YSize = 5;
        ta.ta_Flags = FPF_DESIGNED;
        font = OpenDiskFont(&ta);
        ta.ta_Flags = 0;
        probe_s("  designed, 5: ");
        if (font)
        {
            probe_dec(font->tf_LoChar); probe_ch(','); probe_dec(font->tf_YSize);
        }
        else
            probe_ch('-');
        probe_s(", memory font open: "); probe_dec(g_memory[i].tf_Accessors);
        probe_ch('\n');
    }
    /* the fonts stay open and the memory fonts in the list until they are taken out */
    for (i = 0; i < VARIANTS; i++)
    {
        RemFont(&g_memory[i]);
        df_delete(g_variants[i].name);
    }
    df_cleanup();
    df_close_libs();
    return 0;
}
