/*
 * CloneScreen: for two seconds a screen with the mode, size, depth, font and pens of the
 * Workbench.
 *
 * Returns 10 if the new screen differs.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>

#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>
#include <string.h>

struct Library *GfxBase, *IntuitionBase;

static LONG depth(struct Screen *scr)
{
    return GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH);
}

static struct Screen *open_like(struct Screen *model)
{
    struct DrawInfo *look = GetScreenDrawInfo(model);
    struct Screen *scr;

    if (!look)
        return NULL;
    scr = OpenScreenTags(NULL,
                         SA_DisplayID, GetVPModeID(&model->ViewPort),
                         SA_Width, model->Width,
                         SA_Height, model->Height,
                         SA_Depth, look->dri_Depth,
                         SA_Font, (ULONG)model->Font,
                         SA_Pens, (ULONG)look->dri_Pens,
                         SA_Title, (ULONG)"Twin of the Workbench",
                         TAG_END);
    FreeScreenDrawInfo(model, look);
    return scr;
}

static int compare(struct Screen *a, struct Screen *b)
{
    printf("%dx%d, %ld planes, %s %d\n", b->Width, b->Height, (long)depth(b), b->Font->ta_Name, b->Font->ta_YSize);
    return a->Width == b->Width && a->Height == b->Height && depth(a) == depth(b) &&
           GetVPModeID(&a->ViewPort) == GetVPModeID(&b->ViewPort) && a->Font->ta_YSize == b->Font->ta_YSize &&
           !strcmp((char *)a->Font->ta_Name, (char *)b->Font->ta_Name) ? 0 : 10;
}

int main(void)
{
    struct Screen *workbench = NULL, *twin = NULL;
    int rc = 20;

    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);      /* GetBitMapAttr() */
    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    if (GfxBase && IntuitionBase)
        workbench = LockPubScreen((STRPTR)"Workbench");
    if (workbench)
    {
        twin = open_like(workbench);
        if (twin)
            rc = compare(workbench, twin);
        UnlockPubScreen(NULL, workbench);
    }
    if (twin)
    {
        Delay(100);
        CloseScreen(twin);
    }
    if (IntuitionBase)
        CloseLibrary(IntuitionBase);
    if (GfxBase)
        CloseLibrary(GfxBase);
    return rc;
}
