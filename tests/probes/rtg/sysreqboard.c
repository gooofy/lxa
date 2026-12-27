/*
 * Probe: the margins of system requesters on screens of the graphics board
 * (see intuition/sysreqmodes).
 *
 * rdd: profile rtg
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
    mode("320x200", 0x50001000, 320, 200, 8, &topaz8);
    mode("320x240", 0x50011000, 320, 240, 8, &topaz8);
    mode("320x256", 0x50091000, 320, 256, 8, &topaz8);
    mode("640x360", 0x50ff1000, 640, 360, 8, &topaz8);
    mode("640x400", 0x50021000, 640, 400, 8, &topaz8);
    mode("640x480", 0x50031000, 640, 480, 8, &topaz8);
    mode("640x512", 0x500a1000, 640, 512, 8, &topaz8);
    mode("672x540", 0x50fe1000, 672, 540, 8, &topaz8);
    mode("800x450", 0x50fd1000, 800, 450, 8, &topaz8);
    mode("800x600", 0x50041000, 800, 600, 8, &topaz8);
    mode("960x540", 0x50fb1000, 960, 540, 8, &topaz8);
    mode("1024x600", 0x50fa1000, 1024, 600, 8, &topaz8);
    mode("1024x768", 0x50051000, 1024, 768, 8, &topaz8);
    return 0;
}
