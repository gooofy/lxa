/*
 * Test (Phase 294): how long Text() takes in fonts of 1 to 8 planes, in emulated
 * milliseconds for 5 times 60 characters, or 100 times one, 16 rows high.  console_gtest has the
 * limits.  "mode planes: ms" on a line of its own.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <devices/timer.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/timer_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>
#include <inline/graphics.h>
#include <inline/timer.h>
#include "../../probes/probe.h"

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
struct GfxBase *GfxBase = NULL;
struct Device *TimerBase = NULL;

static UWORD planes[8][16];
static ULONG loc[2] = { 8, 8 };
static struct ColorTextFont font;

int main(void)
{
    static const struct { const char *name; UBYTE mode, n, len; } modes[] = {
        { "JAM1", JAM1, 5, 60 }, { "JAM2", JAM2, 5, 60 }, { "INVERSVID", INVERSVID, 5, 60 },
        { "letters", JAM1, 100, 1 },
    };
    static const char str[] = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
    struct TextFont *tf = &font.ctf_TF;
    struct timerequest tr;
    struct RastPort rp;
    WORD p, r, i, m;

    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    if (!GfxBase || OpenDevice((STRPTR)TIMERNAME, UNIT_ECLOCK, (struct IORequest *)&tr, 0))
        return 20;
    TimerBase = tr.tr_node.io_Device;
    for (p = 0; p < 8; p++)
        for (r = 0; r < 16; r++)
            planes[p][r] = (UWORD)((0x5a00 << (p & 1)) ^ (r * 257));
    tf->tf_Message.mn_Node.ln_Type = NT_FONT;
    tf->tf_Message.mn_Node.ln_Name = (char *)"colorspeed.font";
    tf->tf_YSize = 16;
    tf->tf_Style = FSF_COLORFONT;
    tf->tf_Flags = FPF_DESIGNED;
    tf->tf_XSize = 8;
    tf->tf_Baseline = 12;
    tf->tf_BoldSmear = 1;
    tf->tf_LoChar = tf->tf_HiChar = 'A';
    tf->tf_CharData = planes[0];
    tf->tf_Modulo = 2;
    tf->tf_CharLoc = loc;
    font.ctf_Flags = CT_COLORFONT;
    font.ctf_FgColor = 1;
    for (p = 0; p < 8; p++)
        font.ctf_CharData[p] = planes[p];
    AddFont(tf);
    InitRastPort(&rp);
    if (!(rp.BitMap = AllocBitMap(640, 20, 8, BMF_CLEAR, NULL)))
        return 20;
    SetFont(&rp, tf);
    SetAPen(&rp, 1);
    for (m = 0; m < 4; m++)
        for (p = 1; p <= 8; p++)
        {
            struct EClockVal begun, now;
            ULONG rate;

            font.ctf_Depth = p;
            SetDrMd(&rp, modes[m].mode);
            Delay(1);
            ReadEClock(&begun);
            for (i = 0; i < modes[m].n; i++)
            {
                Move(&rp, 0, 13);
                Text(&rp, (STRPTR)str, modes[m].len);
            }
            WaitBlit();
            rate = ReadEClock(&now);
            probe_s(modes[m].name);
            probe_ch(' ');
            probe_dec(p);
            probe_s(": ");
            probe_dec((now.ev_lo - begun.ev_lo) / (rate / 1000));
            probe_ch('\n');
        }
    RemFont(tf);
    FreeBitMap(rp.BitMap);
    CloseDevice((struct IORequest *)&tr);
    CloseLibrary((struct Library *)GfxBase);
    return 0;
}
