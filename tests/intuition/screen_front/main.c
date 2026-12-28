/*
 * screen_front - screens of different modes that change places, for the
 * driver screenview_gtest.
 *
 * A window on the Workbench screen and, on demand, one on a 320x256 lores
 * screen print the keys and buttons they get.  Keys work the screens:
 *   o  open the lores screen      b  open it behind the others
 *   t  send it to the back        f  bring it to the front
 *   d  drag it 20 lines down (the Workbench screen when it is not there)
 *   c  close it
 *   q  quit
 * Its windows cover the screens' title bars; with the argument "bar" they are
 * behind them.  The lores screen is filled with pen 1, 0xff0000; with the argument
 * "small" its bitmap is the program's own and 64 lines high, in memory full of ones.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/view.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <stdio.h>
#include <string.h>

/* a backdrop window is behind the screen's title bar, which takes the clicks
 * there (AmigaOS 3.1, probe intuition/depthlist) */
static BOOL backdrop;

static struct BitMap small_map;

static struct BitMap *small_bitmap(void)
{
    ULONG size = RASSIZE(320, 256);
    UBYTE *mem = AllocMem(2 * size, MEMF_CHIP);

    if (!mem)
        return NULL;
    memset(mem, 0xff, 2 * size);
    InitBitMap(&small_map, 2, 320, 64);
    small_map.Planes[0] = mem;
    small_map.Planes[1] = mem + size;
    return &small_map;
}

static struct Window *open_window(struct Screen *s)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 0, WA_Top, 0, WA_Width, s->Width,
                          WA_Height, s->Height, WA_Borderless, TRUE, WA_Backdrop, backdrop, WA_Activate, TRUE,
                          WA_RMBTrap, TRUE, WA_IDCMP, IDCMP_VANILLAKEY | IDCMP_MOUSEBUTTONS, TAG_DONE);
}

int main(int argc, char **argv)
{
    struct Screen *wb = LockPubScreen(NULL), *lo = NULL;
    struct Window *w, *lw = NULL;
    BOOL done = FALSE;
    struct BitMap *own = argc > 1 && argv[1][0] == 's' ? small_bitmap() : NULL;

    backdrop = argc > 1 && !own;
    w = wb ? open_window(wb) : NULL;
    if (!w)
        return 20;
    printf("READY\n");
    fflush(stdout);
    while (!done)
    {
        struct IntuiMessage *m;
        struct Window *from = w;
        ULONG class, code;
        WORD x, y;

        Wait((1L << w->UserPort->mp_SigBit) | (lw ? 1L << lw->UserPort->mp_SigBit : 0));
        m = (struct IntuiMessage *)GetMsg(w->UserPort);
        if (!m && lw)
        {
            m = (struct IntuiMessage *)GetMsg(lw->UserPort);
            from = lw;
        }
        if (!m)
            continue;
        SetSignal(1L << from->UserPort->mp_SigBit, 1L << from->UserPort->mp_SigBit);    /* there may be more */
        class = m->Class;
        code = m->Code;
        x = m->MouseX;
        y = m->MouseY;
        ReplyMsg((struct Message *)m);
        if (class == IDCMP_MOUSEBUTTONS)
            printf("%s button %02lx %d,%d\n", from == lw ? "lores" : "wb", code, x, y);
        if (class == IDCMP_VANILLAKEY)
        {
            switch (code)
            {
                case 'o':
                case 'b':
                    if (!lo)
                        lo = OpenScreenTags(NULL, SA_DisplayID, LORES_KEY, SA_Width, 320, SA_Height, 256,
                                            SA_Depth, 2, SA_Title, "Lores", SA_Behind, code == 'b',
                                            own ? SA_BitMap : TAG_IGNORE, (ULONG)own, TAG_DONE);
                    if (lo && !lw)
                        lw = open_window(lo);
                    if (lw)
                    {
                        SetRGB4(&lo->ViewPort, 1, 15, 0, 0);
                        SetRast(lw->RPort, 1);
                        if (code == 'b')
                            ActivateWindow(w);
                    }
                    break;
                case 't':
                    if (lo)
                        ScreenToBack(lo);
                    ActivateWindow(w);
                    break;
                case 'f':
                    if (lo)
                        ScreenToFront(lo);
                    if (lw)
                        ActivateWindow(lw);
                    break;
                case 'd':
                    MoveScreen(lo ? lo : wb, 0, 20);
                    break;
                case 'c':
                    if (lw)
                        CloseWindow(lw);
                    if (lo)
                        CloseScreen(lo);
                    lw = NULL;
                    lo = NULL;
                    ActivateWindow(w);
                    break;
                case 'q':
                    done = TRUE;
                    break;
            }
            printf("%s key %c\n", from == w ? "wb" : "lores", (int)code);
        }
        fflush(stdout);
    }
    if (lw)
        CloseWindow(lw);
    if (lo)
        CloseScreen(lo);
    CloseWindow(w);
    UnlockPubScreen(NULL, wb);
    return 0;
}
