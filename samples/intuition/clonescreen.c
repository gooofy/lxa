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
    ULONG mode = GetVPModeID(&model->ViewPort);
    struct DrawInfo *look = mode == INVALID_ID ? NULL : GetScreenDrawInfo(model);
    struct Screen *scr;

    if (!look)
        return NULL;
    scr = OpenScreenTags(NULL,
                         SA_DisplayID, mode,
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

static BOOL same_pens(struct Screen *a, struct Screen *b)
{
    struct DrawInfo *la = GetScreenDrawInfo(a), *lb = GetScreenDrawInfo(b);
    BOOL same = la && lb && la->dri_NumPens == lb->dri_NumPens &&
                !memcmp(la->dri_Pens, lb->dri_Pens, la->dri_NumPens * sizeof(la->dri_Pens[0]));

    if (la)
        FreeScreenDrawInfo(a, la);
    if (lb)
        FreeScreenDrawInfo(b, lb);
    return same;
}

static int compare(struct Screen *a, struct Screen *b)
{
    printf("%dx%d, %ld planes, %s %d\n", b->Width, b->Height, (long)depth(b), b->Font->ta_Name, b->Font->ta_YSize);
    return a->Width == b->Width && a->Height == b->Height && depth(a) == depth(b) &&
           GetVPModeID(&a->ViewPort) == GetVPModeID(&b->ViewPort) && a->Font->ta_YSize == b->Font->ta_YSize &&
           !strcmp((char *)a->Font->ta_Name, (char *)b->Font->ta_Name) && same_pens(a, b) ? 0 : 10;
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
