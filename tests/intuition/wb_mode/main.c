/*
 * WBMode: prints width, height, depth and mode of the Workbench screen, and of
 * a screen that is opened like it (tests/rdd/test_workbench_mode.py).
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/intuition.h>
#include <inline/graphics.h>

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;

static void show(const char *name, struct Screen *s)
{
    Printf((STRPTR)"%s %ldx%ldx%ld 0x%08lx\n", (ULONG)name, (LONG)s->Width, (LONG)s->Height,
           (LONG)s->BitMap.Depth, GetVPModeID(&s->ViewPort));
}

int main(void)
{
    static const UWORD pens[] = { (UWORD)~0 };
    struct Screen *s;
    int result = 20;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    if (IntuitionBase && GfxBase)
    {
        s = LockPubScreen((STRPTR)"Workbench");
        if (s)
        {
            show("Workbench", s);
            UnlockPubScreen(NULL, s);
        }
        s = OpenScreenTags(NULL, SA_LikeWorkbench, TRUE, SA_Pens, (ULONG)pens, TAG_DONE);
        if (s)
        {
            show("like it", s);
            CloseScreen(s);
            result = 0;
        }
    }
    if (GfxBase)
        CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase)
        CloseLibrary((struct Library *)IntuitionBase);
    return result;
}
