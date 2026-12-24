/*
 * Probe (Phase 281): a console window is uncovered and its text scrolls
 * before the damage is repaired, or it scrolls while a part is covered.  What
 * is on screen a moment later.  The refresh of another window delays the
 * repair on systems that need LayerInfo for it.
 */
#include <dos/dostags.h>
#include <clib/dos_protos.h>
#include <clib/layers_protos.h>
#include "conmap.h"
#include <inline/dos.h>
#include <inline/layers.h>

#define TEXT "HEHEHEHEHEHEHEHEHEHE\nEEEEEEEEEEEEEEEEEE\nHHHHHHHHHHHHHHHH\nEHEHEHEHEHEHEH\nHH"

extern struct DosLibrary *DOSBase;
struct Library *LayersBase;

static struct Window *other, *c;
static volatile BOOL held, freed;

static void cover(WORD top, WORD height)
{
    c = OpenWindowTags(NULL, WA_Left, 10, WA_Top, top, WA_Width, 110, WA_Height, height, TAG_END);
    Delay(5);
}

static void uncover(void)
{
    CloseWindow(c);
    c = NULL;
}

static void show(const char *label)
{
    Delay(8);
    probe_s(label);
    con_map();
    probe_ch('\n');
    probe_flush();
}

static void holder(void)
{
    LockLayer(0, w->WLayer);
    uncover();
    held = TRUE;
    Delay(5);
    UnlockLayer(w->WLayer);
    Forbid();
    freed = TRUE;
}

int main(void)
{
    static const struct { const char *name, *seq; } seqs[] = {
        { "line feeds", "\nEE\nHH" },
        { "form feed first", "\f\nEE\nHH" }, { "reverse index", "\2331;1H\215\215" },
        { "insert characters", "\2332;1H\2333@" }, { "delete characters", "\2331;2H\2333P" },
    };
    int i;

    if (!cm_init())
        return 20;
    LayersBase = OpenLibrary((STRPTR)"layers.library", 37);
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 60,
                       WA_Title, (ULONG)"C", WA_SimpleRefresh, TRUE, TAG_END);
    other = OpenWindowTags(NULL, WA_Left, 300, WA_Top, 120, WA_Width, 100, WA_Height, 60,
                           WA_SimpleRefresh, TRUE, TAG_END);
    if (!LayersBase || !w || !other)
        return 20;
    Delay(10);
    io->io_Data = (APTR)w;
    io->io_Length = sizeof(struct Window);
    if (OpenDevice((STRPTR)"console.device", CONU_CHARMAP, (struct IORequest *)io, 0))
        return 20;
    cu = (struct ConUnit *)io->io_Unit;

    for (i = 0; i < (int)(sizeof(seqs) / sizeof(seqs[0])); i++) {
        P_SECTION(seqs[i].name);
        con("\f" TEXT);
        cover(40, 100);
        uncover();
        con(seqs[i].seq);
        show("at once");

        con("\f" TEXT);
        cover(40, 100);
        BeginRefresh(other);
        uncover();
        Delay(3);
        con(seqs[i].seq);
        con(seqs[i].seq);
        EndRefresh(other, TRUE);
        show("twice, another window refreshing");

        con("\f" TEXT);
        cover(45, 15);
        con(seqs[i].seq);
        show("partly covered");
        uncover();
        show("uncovered");

        con("\f" TEXT);
        cover(40, 100);
        held = freed = FALSE;
        CreateNewProcTags(NP_Entry, (ULONG)holder, NP_StackSize, 16384, TAG_END);
        while (!held)
            Delay(1);
        con(seqs[i].seq);
        while (!freed)
            Delay(1);
        show("layer locked by another task");
    }
    con_close();
    CloseWindow(other);
    CloseWindow(w);
    CloseLibrary(LayersBase);
    cm_exit();
    return 0;
}
