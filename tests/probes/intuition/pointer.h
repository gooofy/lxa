/*
 * pointer.h - which mouse pointer does Intuition show?  GfxBase->SimpleSprites[0]
 * is its sprite: the pixels that the display hardware reads (probes pointer*).
 */
#include <exec/memory.h>
#include <exec/ports.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <graphics/gfxbase.h>
#include <graphics/sprite.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/pointerclass.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/alib_protos.h>
#include <string.h>
#include "probe.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct MsgPort *g_iport;
static struct IOStdReq *g_ireq;
static struct Preferences g_prefs;

/* images whose first row says which one it is */
static UWORD __chip g_a[2 * 18], __chip g_b[2 * 18], __chip g_c[2 * 18];

static void fill(UWORD *image, UWORD value)
{
    WORD i;

    for (i = 0; i < 32; i++)
        image[2 + i] = value;
    image[0] = image[1] = image[34] = image[35] = 0;
}

static BOOL pointer_begin(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    g_iport = CreateMsgPort();
    g_ireq = (struct IOStdReq *)CreateIORequest(g_iport, sizeof(*g_ireq));
    if (!IntuitionBase || !GfxBase || !g_ireq ||
        OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)g_ireq, 0))
        return FALSE;
    GetPrefs(&g_prefs, sizeof(g_prefs));
    fill(g_a, 0xaaaa);
    fill(g_b, 0xbbbb);
    fill(g_c, 0xcccc);
    return TRUE;
}

static void pointer_end(void)
{
    CloseDevice((struct IORequest *)g_ireq);
    DeleteIORequest((struct IORequest *)g_ireq);
    DeleteMsgPort(g_iport);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
}

static void event(UBYTE class, UBYTE subclass, UWORD code, UWORD qualifier, APTR address)
{
    struct InputEvent ie;

    memset(&ie, 0, sizeof(ie));
    ie.ie_Class = class;
    ie.ie_SubClass = subclass;
    ie.ie_Code = code;
    ie.ie_Qualifier = qualifier;
    ie.ie_EventAddress = address;
    g_ireq->io_Command = IND_WRITEEVENT;
    g_ireq->io_Data = &ie;
    g_ireq->io_Length = sizeof(ie);
    DoIO((struct IORequest *)g_ireq);
}

static void mouse_to(struct Screen *screen, WORD x, WORD y)
{
    struct IEPointerPixel pp;

    pp.iepp_Screen = screen;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    event(IECLASS_NEWPOINTERPOS, IESUBCLASS_PIXEL, IECODE_NOBUTTON, 0, &pp);
    Delay(3);
}

static void button(UWORD code)
{
    event(IECLASS_RAWMOUSE, 0, code, IEQUALIFIER_RELATIVEMOUSE, NULL);
    Delay(5);
}

/* a window without a frame that would be in the way */
static struct Window *pointer_window(struct Screen *screen, WORD left, BOOL activate)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)screen, WA_Left, left, WA_Top, 30, WA_Width, 150,
                                      WA_Height, 60, WA_DragBar, TRUE, WA_Title, (ULONG)"Pointer",
                                      WA_Activate, activate, TAG_END);

    Delay(5);
    return w;
}

static struct Screen *pointer_screen(ULONG mode, WORD depth)
{
    return OpenScreenTags(NULL, SA_DisplayID, mode, SA_Depth, depth, SA_Title, (ULONG)"Pointer", TAG_END);
}

static const struct SimpleSprite *sprite(void)
{
    return GfxBase->SimpleSprites ? GfxBase->SimpleSprites[0] : NULL;
}

/* the name of the pointer that is shown */
static const char *shown(void)
{
    const struct SimpleSprite *s = sprite();
    const UWORD *w;

    if (!s || !s->posctldata)
        return "nothing";
    w = s->posctldata + 2 * ((const struct ExtSprite *)s)->es_wordwidth;
    if (s->height == 0)
        return "no rows";
    if (!memcmp(w, g_prefs.PointerMatrix + 2, 8))
        return "default";
    switch (w[0])
    {
        case 0xaaaa: return "A";
        case 0xbbbb: return "B";
        case 0xcccc: return "C";
        case 0:      return w[1] ? "other" : "empty";
        case 0xeeee: return "changed";
    }
    return "other";
}

static void p_shown(const char *label)
{
    P_STR(label, shown());
}

/* its size and the words of its first rows as well */
static void p_sprite(const char *label, WORD rows)
{
    const struct SimpleSprite *s = sprite();
    WORD i, n;

    probe_s(label);
    probe_s(" = ");
    if (s && s->posctldata)
    {
        n = ((const struct ExtSprite *)s)->es_wordwidth;
        probe_s("height ");
        probe_dec(s->height);
        probe_s(" words ");
        probe_dec(n);
        probe_s(" at ");
        probe_dec((WORD)s->x);
        probe_ch(',');
        probe_dec((WORD)s->y);
        for (i = 0; i < rows * 2 * n; i++)
        {
            probe_s(i % (2 * n) ? " " : " | ");
            probe_hex(s->posctldata[2 * n + i], 4);
        }
    }
    else
        probe_s("nothing");
    probe_ch('\n');
}

/* what a program sees in its window */
static void p_window(const char *label, const struct Window *w)
{
    probe_s(label);
    probe_s(": ");
    probe_s(!w->Pointer ? "NULL" : w->Pointer == g_a ? "A" : w->Pointer == g_b ? "B" : w->Pointer == g_c ? "C" : "other");
    probe_s(" height ");
    probe_dec(w->PtrHeight);
    probe_s(" width ");
    probe_dec(w->PtrWidth);
    probe_s(" offset ");
    probe_dec(w->XOffset);
    probe_ch(',');
    probe_dec(w->YOffset);
    probe_ch('\n');
}
