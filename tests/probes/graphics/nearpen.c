/*
 * Probe: which pen is the nearest to a colour, and when ObtainBestPen() finds
 * it good enough.  Final Writer chooses all its pens with FindColor().
 *
 * Screens of 16 colours with 2-13 pens in use, 60 colours each: a third any,
 * the rest near a used pen; all bits of the guns differ.  One line per screen
 * and precision: the pen of ObtainBestPen(), a slash, the pen of FindColor().
 */
#include <exec/types.h>
#include <graphics/view.h>
#include <intuition/screens.h>
#include <utility/tagitem.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include "probe.h"

struct GfxBase *GfxBase = NULL;
struct IntuitionBase *IntuitionBase = NULL;

static ULONG seed = 777;

static ULONG rnd8(void)
{
    seed = seed * 1103515245UL + 12345UL;
    return (seed >> 16) & 255;
}

static ULONG rnd32(void)
{
    ULONG a = rnd8(), b = rnd8(), c = rnd8();

    return a << 24 | b << 16 | c << 8 | rnd8();
}

int main(void)
{
    static const WORD precision[] = {-1, 0, 16, 32, 64};
    WORD k, i, j;

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);

    for (k = 0; k < 24; k++)
    {
        struct Screen *s = OpenScreenTags(NULL, SA_Depth, 4, SA_SharePens, TRUE, TAG_END);
        struct ColorMap *cm = s->ViewPort.ColorMap;
        WORD used = 2 + k % 12;

        for (i = 0; i < 16; i++)
        {
            ULONG r = rnd8() * 0x01010101UL, g = rnd8() * 0x01010101UL, b = rnd8() * 0x01010101UL;

            SetRGB32CM(cm, i, r, g, b);
            if (i < used)
                ObtainPen(cm, i, r, g, b, 0);
        }
        for (j = 0; j < 5; j++)
        {
            probe_dec(used);
            probe_s(" used, precision ");
            probe_dec(precision[j]);
            probe_ch(':');
            for (i = 0; i < 12; i++)
            {
                ULONG c[3];
                LONG pen, n;

                for (n = 0; n < 3; n++)
                    c[n] = rnd32();
                if (i % 3)
                {
                    ULONG near[3];

                    GetRGB32(cm, rnd8() % used, 1, near);
                    for (n = 0; n < 3; n++)
                        c[n] = (near[n] & 0xff000000) + ((c[n] >> (i % 3 + 2)) & 0x1fffffff);
                }
                pen = ObtainBestPen(cm, c[0], c[1], c[2], OBP_Precision, precision[j], TAG_END);
                probe_ch(' ');
                probe_dec(pen);
                probe_ch('/');
                probe_dec(FindColor(cm, c[0], c[1], c[2], 15));
                if (pen >= used)
                    ReleasePen(cm, pen);
            }
            probe_ch('\n');
        }
        CloseScreen(s);
    }

    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
