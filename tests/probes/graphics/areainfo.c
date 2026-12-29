/*
 * Probe (Task S12g): where InitArea() puts the flags of the vectors.  The
 * distance is a signed word: with 15000 vectors they lie 5536 bytes before the
 * vectors.  PageStream has them there; on lxa they went into other memory.
 */
#include <exec/types.h>
#include <graphics/rastport.h>
#include <clib/graphics_protos.h>
#include <inline/graphics.h>
#include "probe.h"
extern struct GfxBase *GfxBase;
int main(void)
{
    static WORD buf[50];
    static const LONG n[] = { 1, 5, 20, 8191, 8192, 15000, 16384 };
    WORD i;
    for (i = 0; i < 7; i++) {
        struct AreaInfo ai;
        InitArea(&ai, buf, n[i]);
        P_LONG("vectors", n[i]);
        P_LONG("  VctrTbl", (LONG)ai.VctrTbl - (LONG)buf);
        P_LONG("  VctrPtr", (LONG)ai.VctrPtr - (LONG)buf);
        P_LONG("  FlagTbl", (LONG)ai.FlagTbl - (LONG)buf);
        P_LONG("  FlagPtr", (LONG)ai.FlagPtr - (LONG)buf);
        P_LONG("  Count", ai.Count);
        P_LONG("  MaxCount", ai.MaxCount);
    }
    return 0;
}
