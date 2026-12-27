/*
 * Probe: the margins of system requesters follow the shape of the screen's
 * pixels.  A requester of each kind on screens of six modes: the window,
 * the buttons and the recessed frame around the text.
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/text.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <clib/dos_protos.h>
#include "idump.h"
#include "reqprobe.h"

struct Library *IntuitionBase;
struct Library *GfxBase;
extern struct DosLibrary *DOSBase;

int main(void)
{
    static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = OpenLibrary((STRPTR)"graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        return 20;
    mode("lores", 0x21000, 320, 256, 2, &topaz8);
    mode("lores laced", 0x21004, 320, 512, 2, &topaz8);
    mode("hires", 0x29000, 640, 256, 2, &topaz8);
    mode("hires laced", 0x29004, 640, 512, 2, &topaz8);
    mode("super hires", 0x29020, 1280, 256, 2, &topaz8);
    mode("super hires laced", 0x29024, 1280, 512, 2, &topaz8);
    return 0;
}
