/*
 * FONTS: with two drawers: what AvailFonts() lists and OpenDiskFont() finds, also of
 * a name that both have, with different sizes; and with a drawer that is there twice.
 * The fonts are the probe's own.
 */
#include "dfprobe.h"
#include <dos/dosextens.h>
#include <clib/dos_protos.h>
#include <inline/dos.h>

static const struct df_entry two_e[] = { { "lxtwo/9", 9, 0, PF, 0 } };
static const struct df_entry again_e[] = { { "lxprop/14", 14, 0, PF, 0 } };
static const struct df_spec more[] = {
    { "second/lxtwo/9",   "lxtwo",    9, 0, PF, 32, 90, 1, 1, 0, 5 },
    { "second/lxprop/14", "lxprop14", 14, 0, PF, 32, 90, 1, 1, 0, 6 },
};
static const char *const drawers[] = { "second", "second/lxtwo", "second/lxprop" };

static UBYTE buf[8192];

/* the entries of the two fonts, sorted by size: the order of a drawer is the file system's */
static void list(const char *label)
{
    struct AvailFontsHeader *afh = (struct AvailFontsHeader *)buf;
    struct AvailFonts *af = (struct AvailFonts *)(afh + 1);
    WORD size, i;

    P_LONG(label, AvailFonts((STRPTR)buf, sizeof(buf), AFF_DISK));
    for (size = 0; size < 20; size++)
        for (i = 0; i < afh->afh_NumEntries; i++) {
            const char *name = (const char *)af[i].af_Attr.ta_Name;

            if (af[i].af_Attr.ta_YSize == size && (!strcmp(name, "lxtwo.font") || !strcmp(name, "lxprop.font"))) {
                probe_s("  ");
                probe_s(name);
                probe_ch(' ');
                probe_dec(size);
                probe_ch('\n');
            }
        }
}

/* adds the drawer to FONTS: */
static BOOL add_drawer(const char *path)
{
    BPTR drawer = Lock((STRPTR)path, SHARED_LOCK);

    if (drawer && AssignAdd((STRPTR)"FONTS", drawer))
        return TRUE;
    UnLock(drawer);
    return FALSE;
}

/* how many drawers GetDeviceProc() gives for FONTS: */
static LONG count_drawers(void)
{
    struct DevProc *dp = NULL;
    LONG n = 0;

    while (n < 10 && (dp = GetDeviceProc((STRPTR)"FONTS:", dp)))
        n++;
    FreeDeviceProc(dp);
    return n;
}

static void open_font(const char *name, UWORD size)
{
    struct TextAttr ta = { (STRPTR)name, size, 0, FPF_DESIGNED };
    struct TextFont *tf = OpenDiskFont(&ta);

    probe_s(name);
    probe_ch(' ');
    probe_dec(size);
    probe_s(": ");
    probe_dec(tf ? tf->tf_YSize : 0);
    probe_ch('\n');
    if (tf)
        CloseFont(tf);
}

int main(void)
{
    BPTR second = 0;
    WORD i;
    BOOL ok;

    if (df_open_libs())
        return 20;
    ok = df_setup();
    for (i = 0; i < 3; i++) {
        char path[64];
        BPTR l;

        strcpy(path, DF_DIR "/");
        strcat(path, drawers[i]);
        if ((l = CreateDir((STRPTR)path)))
            UnLock(l);
    }
    ok = ok && df_write_font(&more[0]) && df_write_font(&more[1])
         && df_write_contents("second/lxtwo.font", FCH_ID, two_e, 1)
         && df_write_contents("second/lxprop.font", FCH_ID, again_e, 1);
    list("one drawer");
    ok = ok && add_drawer(DF_DIR "/second");
    P_BOOL("second drawer", ok);
    if (ok) {
        list("two drawers");
        open_font("lxtwo.font", 9);
        open_font("lxprop.font", 11);
        open_font("lxprop.font", 14);
        P_BOOL("second drawer again", add_drawer(DF_DIR "/second"));
        list("the second one twice");
        P_BOOL("first drawer again", add_drawer(DF_DIR));
        list("both twice");
        P_LONG("drawers", count_drawers());
        second = Lock((STRPTR)DF_DIR "/second", SHARED_LOCK);
        RemAssignList((STRPTR)"FONTS", second);
        RemAssignList((STRPTR)"FONTS", second);
    }
    UnLock(second);
    df_delete("second/lxtwo.font");
    df_delete("second/lxprop.font");
    df_delete(more[0].file);
    df_delete(more[1].file);
    for (i = 2; i >= 0; i--)
        df_delete(drawers[i]);
    df_cleanup();
    df_close_libs();
    return ok ? 0 : 5;
}
