/*
 * Probe (Task V1): what the command Info says about a disk, its "Full" and its size in
 * particular.  The numbers come from an Info() of the probe's own, or
 * from a DoPkt(), which is what the command of 3.1 calls.  (With no blocks at all that
 * one never ends.)
 */
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include "probe.h"

static const struct { LONG blocks, used, size; } g_disks[] =
{
    { 1000, 0, 512 }, { 1000, 5, 512 }, { 1000, 10, 512 }, { 1000, 994, 512 }, { 1000, 999, 512 }, { 1000, 1000, 512 },
    { 1050, 1050, 512 }, { 150, 75, 512 }, { 150, 150, 512 }, { 1758, 1757, 512 }, { 1758, 1758, 512 }, { 199, 198, 512 }, { 199, 199, 512 },
    { 99, 50, 512 }, { 99, 99, 512 }, { 7, 3, 512 }, { 7, 7, 512 }, { 201, 1, 512 }, { 201, 2, 512 }, { 199, 1, 512 }, { 301, 1, 512 }, { 301, 2, 512 },
    { 4194303, 0, 512 }, { 4194303, 41943, 512 }, { 4194303, 2097151, 512 }, { 4194303, 4152359, 512 }, { 4194303, 4194302, 512 }, { 4194303, 20971, 512 }, { 4194303, 20972, 512 }, { 4194303, 4173331, 512 }, { 4194303, 4173332, 512 }, { 1000000, 5000, 512 }, { 1000000, 4999, 512 },
    { 4194303, 4194303, 512 }, { 19998, 9999, 512 }, { 20000, 10000, 512 }, { 20480, 10000, 512 },
};

static LONG (*g_info)(BPTR lock __asm("d1"), struct InfoData *id __asm("d2"), struct DosLibrary *base __asm("a6"));
static volatile UWORD g_disk, g_asked;

static LONG (*g_dopkt)(struct MsgPort *port __asm("d1"), LONG action __asm("d2"), LONG a1 __asm("d3"), LONG a2 __asm("d4"),
                       LONG a3 __asm("d5"), LONG a4 __asm("d6"), LONG a5 __asm("d7"), struct DosLibrary *base __asm("a6"));

static void fill(struct InfoData *id)
{
    id->id_NumBlocks = g_disks[g_disk].blocks;
    id->id_NumBlocksUsed = g_disks[g_disk].used;
    id->id_BytesPerBlock = g_disks[g_disk].size;
    g_asked++;
}

static LONG my_dopkt(register struct MsgPort *port __asm("d1"), register LONG action __asm("d2"), register LONG a1 __asm("d3"),
                     register LONG a2 __asm("d4"), register LONG a3 __asm("d5"), register LONG a4 __asm("d6"),
                     register LONG a5 __asm("d7"), register struct DosLibrary *base __asm("a6"))
{
    LONG ok = g_dopkt(port, action, a1, a2, a3, a4, a5, base);

    if (action == ACTION_DISK_INFO)
        fill((struct InfoData *)BADDR(a1));
    return ok;
}

static LONG my_info(register BPTR lock __asm("d1"), register struct InfoData *id __asm("d2"),
                    register struct DosLibrary *base __asm("a6"))
{
    LONG ok = g_info(lock, id, base);

    fill(id);
    return ok;
}

int main(void)
{
    static char text[400];
    BPTR nil = Open((STRPTR)"NIL:", MODE_OLDFILE), out;
    LONG len, i;

    g_info = (APTR)SetFunction((struct Library *)DOSBase, -114, (APTR)my_info);
    g_dopkt = (APTR)SetFunction((struct Library *)DOSBase, -240, (APTR)my_dopkt);
    for (g_disk = 0; g_disk < sizeof(g_disks) / sizeof(g_disks[0]); g_disk++)
    {
        probe_dec(g_disks[g_disk].used);
        probe_s(" of ");
        probe_dec(g_disks[g_disk].blocks);
        probe_ch('\n');
        out = Open((STRPTR)"T:infofull", MODE_NEWFILE);
        g_asked = 0;
        SystemTags((STRPTR)"Info RAM:", SYS_Input, nil, SYS_Output, out, TAG_END);
        Close(out);
        out = Open((STRPTR)"T:infofull", MODE_OLDFILE);
        len = Read(out, text, sizeof(text) - 1);
        Close(out);
        /* the line of the disk */
        for (i = 0; i < len; i++)
            if (text[i] == 'R' && text[i + 1] == 'A' && text[i + 2] == 'M')
                while (i < len && text[i] != '\n')
                    probe_ch(text[i++]);
        probe_s(g_asked ? "\n" : "\nInfo() was not called\n");
    }
    SetFunction((struct Library *)DOSBase, -114, (APTR)g_info);
    SetFunction((struct Library *)DOSBase, -240, (APTR)g_dopkt);
    DeleteFile((STRPTR)"T:infofull");
    Close(nil);
    return 0;
}
