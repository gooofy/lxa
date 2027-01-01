/*
 * AvailFonts: lists the fonts in memory and on disk and opens each of them.
 *
 * Returns 10 if AvailFonts() and OpenDiskFont() do not agree, or if the ROM's
 * topaz 8 and 9 are not in the list.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <diskfont/diskfont.h>

#include <clib/diskfont_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>

#include <stdio.h>
#include <string.h>

struct Library *DiskfontBase, *GfxBase;

/* The list, in memory that the caller frees with FreeVec().  AvailFonts() returns how many
 * bytes the buffer was too small; the list may grow until the next call. */
static struct AvailFontsHeader *read_list(void)
{
    struct AvailFontsHeader *list;
    LONG size = sizeof(*list), missing;

    while ((list = AllocVec(size, MEMF_CLEAR)))
    {
        missing = AvailFonts((STRPTR)list, size, AFF_MEMORY | AFF_DISK);
        if (missing <= 0)
            break;
        printf("%ld bytes are %ld too few\n", (long)size, (long)missing);
        FreeVec(list);
        size += missing;
    }
    return list;
}

static BOOL opens(struct TextAttr *attr)
{
    struct TextFont *font = OpenDiskFont(attr);
    BOOL same = font && font->tf_YSize == attr->ta_YSize;

    if (font)
        CloseFont(font);
    return same;
}

static int list_fonts(void)
{
    struct AvailFontsHeader *list = read_list();
    struct AvailFonts *entry;
    int i, rom_sizes = 0, rc = 0;

    if (!list)
        return 20;
    entry = (struct AvailFonts *)(list + 1);
    for (i = 0; i < list->afh_NumEntries; i++, entry++)
    {
        struct TextAttr *attr = &entry->af_Attr;
        BOOL ok = opens(attr);

        printf("%s %d, %s%s\n", attr->ta_Name, attr->ta_YSize, entry->af_Type & AFF_DISK ? "disk" : "memory",
               ok ? "" : ": does not open");
        if (!ok)
            rc = 10;
        if (entry->af_Type & AFF_MEMORY && !strcmp((char *)attr->ta_Name, "topaz.font"))
            rom_sizes |= attr->ta_YSize == 8 ? 1 : attr->ta_YSize == 9 ? 2 : 0;
    }
    FreeVec(list);
    return rom_sizes == 3 ? rc : 10;
}

int main(void)
{
    int rc = 20;

    GfxBase = OpenLibrary((STRPTR)"graphics.library", 37);
    DiskfontBase = OpenLibrary((STRPTR)"diskfont.library", 37);
    if (GfxBase && DiskfontBase)
        rc = list_fonts();
    if (DiskfontBase)
        CloseLibrary(DiskfontBase);
    if (GfxBase)
        CloseLibrary(GfxBase);
    return rc;
}
