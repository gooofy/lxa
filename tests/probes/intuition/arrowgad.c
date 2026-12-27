/*
 * Probe: the size of the scroll arrows of sysiclass and of buttongclass
 * gadgets that show them with a height or width of their own (Directory
 * Opus 5 gives its lower arrow the height of the left one), and the mark
 * GACT_BORDERSNIFF on a drag gadget of a program in a window without borders.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;

static UWORD g_pens[] = { (UWORD)~0 };

static void box(const char *label, WORD l, WORD t, WORD w, WORD h)
{
    probe_s(label);
    probe_dec(l); probe_ch(' ');
    probe_dec(t); probe_ch(' ');
    probe_dec(w); probe_ch(' ');
    probe_dec(h); probe_ch('\n');
}

static void arrows(struct DrawInfo *dri, LONG size)
{
    static const char *const name[4] = { "left", "up", "right", "down" };
    struct Image *im[4];
    struct Gadget *g;
    int i, k;

    for (i = 0; i < 4; i++) {
        im[i] = NewObject(NULL, (CONST_STRPTR)"sysiclass", SYSIA_Size, size, SYSIA_Which, LEFTIMAGE + i,
                          SYSIA_DrawInfo, (ULONG)dri, TAG_END);
        if (!im[i])
            continue;
        probe_s(name[i]);
        box(" image: ", im[i]->LeftEdge, im[i]->TopEdge, im[i]->Width, im[i]->Height);
    }
    for (i = 0; i < 4; i++)
        for (k = 0; im[i] && k < 4; k++) {
            g = NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_Image, (ULONG)im[i],
                          k & 1 ? GA_Width : TAG_IGNORE, 12, k & 2 ? GA_Height : TAG_IGNORE, 9,
                          GA_RightBorder, TRUE, TAG_END);
            if (!g)
                continue;
            probe_s(name[i]);
            probe_s(k & 1 ? ", width 12" : "");
            probe_s(k & 2 ? ", height 9" : "");
            box(": ", g->LeftEdge, g->TopEdge, g->Width, g->Height);
            DisposeObject(g);
        }
    for (i = 0; i < 4; i++)
        DisposeObject(im[i]);
}

static UWORD bits[8] = { 0xffff, 0, 0xffff, 0, 0xffff, 0, 0xffff, 0 };
static struct Image plain = { 3, 2, 16, 8, 1, bits, 1, 0, NULL };

static void gadget(const char *label, struct Gadget *g)
{
    if (g) {
        box(label, g->LeftEdge, g->TopEdge, g->Width, g->Height);
        DisposeObject(g);
    }
}

/* other images, larger sizes, and the image or the size set later on */
static void others(struct DrawInfo *dri)
{
    struct Image *im = NewObject(NULL, (CONST_STRPTR)"sysiclass", SYSIA_Size, SYSISIZE_MEDRES,
                                 SYSIA_Which, UPIMAGE, SYSIA_DrawInfo, (ULONG)dri, TAG_END);
    struct Image *fr = NewObject(NULL, (CONST_STRPTR)"fillrectclass", IA_Width, 20, IA_Height, 7, TAG_END);
    struct Gadget *g;

    gadget("larger: ", NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_Image, (ULONG)im, GA_Width, 40,
                                 GA_Height, 30, TAG_END));
    gadget("size first: ", NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_Width, 40, GA_Height, 30,
                                     GA_Image, (ULONG)im, TAG_END));
    gadget("plain image: ", NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_Image, (ULONG)&plain,
                                      GA_Width, 40, GA_Height, 30, TAG_END));
    gadget("fillrectclass: ", NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_Image, (ULONG)fr,
                                        GA_Width, 40, GA_Height, 30, TAG_END));
    gadget("relative width: ", NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_Image, (ULONG)im,
                                         GA_RelWidth, -40, GA_RelHeight, -30, TAG_END));
    gadget("no image: ", NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_Width, 40, GA_Height, 30, TAG_END));
    gadget("select image: ", NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_SelectRender, (ULONG)im,
                                       GA_Width, 40, GA_Height, 30, TAG_END));
    gadget("gadgetclass: ", NewObject(NULL, (CONST_STRPTR)"gadgetclass", GA_Image, (ULONG)im, GA_Width, 40,
                                      GA_Height, 30, TAG_END));
    gadget("GA_LabelImage: ", NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_LabelImage, (ULONG)im,
                                        GA_Width, 40, GA_Height, 30, TAG_END));
    gadget("frbuttonclass: ", NewObject(NULL, (CONST_STRPTR)"frbuttonclass", GA_Image, (ULONG)fr,
                                        GA_Width, 40, GA_Height, 30, TAG_END));
    g = NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_Image, (ULONG)im, TAG_END);
    if (g)
        SetAttrs(g, GA_Width, 40, GA_Height, 30, TAG_END);
    gadget("size set later: ", g);
    g = NewObject(NULL, (CONST_STRPTR)"buttongclass", GA_Width, 40, GA_Height, 30, TAG_END);
    if (g)
        SetAttrs(g, GA_Image, (ULONG)im, TAG_END);
    gadget("image set later: ", g);
    DisposeObject(fr);
    fr = NewObject(NULL, (CONST_STRPTR)"frameiclass", TAG_END);
    g = NewObject(NULL, (CONST_STRPTR)"frbuttonclass", GA_Image, (ULONG)fr, GA_Text, (ULONG)"Text",
                  GA_DrawInfo, (ULONG)dri, GA_Width, 40, GA_Height, 30, TAG_END);
    if (g) {
        box("frame and text: ", g->LeftEdge, g->TopEdge, g->Width, g->Height);
        SetAttrs(g, GA_Width, 90, GA_Height, 80, TAG_END);
        box("size set later: ", g->LeftEdge, g->TopEdge, g->Width, g->Height);
        SetAttrs(g, GA_Image, (ULONG)fr, TAG_END);
        gadget("frame set later: ", g);
    }
    DisposeObject(fr);
    DisposeObject(im);
}

static struct Gadget gad;

static void drag(struct Screen *scr, const char *name, UWORD type, WORD t, WORD w, WORD h, UWORD flags,
                 BOOL borders)
{
    struct Window *win;

    gad.NextGadget = NULL;
    gad.LeftEdge = borders ? 30 : 0;
    gad.TopEdge = t;
    gad.Width = w;
    gad.Height = h;
    gad.Flags = flags | GFLG_GADGHNONE;
    gad.Activation = GACT_IMMEDIATE | GACT_RELVERIFY;
    gad.GadgetType = type;
    win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 20, WA_Top, 20, WA_Width, 84,
                         WA_Height, 150, borders ? TAG_IGNORE : WA_Borderless, TRUE, WA_Gadgets, (ULONG)&gad, TAG_END);
    probe_s(name);
    probe_s(": activation ");
    probe_hex(gad.Activation, 4);
    probe_s(" type ");
    probe_hex(gad.GadgetType, 4);
    probe_ch('\n');
    if (win)
        CloseWindow(win);
}

int main(void)
{
    struct Screen *scr;
    struct DrawInfo *dri;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (!IntuitionBase)
        return 0;
    scr = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 256, SA_Depth, 2, SA_DisplayID, 0x8000,
                         SA_Title, (ULONG)"Probe", SA_Pens, (ULONG)g_pens, TAG_END);
    if (!scr || !(dri = GetScreenDrawInfo(scr)))
        return 0;
    P_SECTION("SYSISIZE_MEDRES");
    arrows(dri, SYSISIZE_MEDRES);
    P_SECTION("SYSISIZE_LOWRES");
    arrows(dri, SYSISIZE_LOWRES);
    P_SECTION("SYSISIZE_HIRES");
    arrows(dri, SYSISIZE_HIRES);
    P_SECTION("others");
    others(dri);
    FreeScreenDrawInfo(scr, dri);
    P_SECTION("no borders");
    drag(scr, "drag, relative width", GTYP_WDRAGGING, 0, 0, 4, GFLG_RELWIDTH, FALSE);
    drag(scr, "drag, height 4", GTYP_WDRAGGING, 0, 84, 4, 0, FALSE);
    drag(scr, "drag, height 40", GTYP_WDRAGGING, 0, 84, 40, 0, FALSE);
    drag(scr, "drag, at 60", GTYP_WDRAGGING, 60, 84, 10, 0, FALSE);
    drag(scr, "drag, at 60, width 20", GTYP_WDRAGGING, 60, 20, 10, 0, FALSE);
    drag(scr, "bool, relative width", GTYP_BOOLGADGET, 0, 0, 4, GFLG_RELWIDTH, FALSE);
    drag(scr, "bool, height 3", GTYP_BOOLGADGET, 0, 84, 3, 0, FALSE);
    drag(scr, "bool, height 4", GTYP_BOOLGADGET, 0, 84, 4, 0, FALSE);
    drag(scr, "bool, at 60", GTYP_BOOLGADGET, 60, 84, 10, 0, FALSE);
    drag(scr, "sizing, at 60", GTYP_SIZING, 60, 84, 10, 0, FALSE);
    drag(scr, "depth, at 60", GTYP_WDEPTH, 60, 84, 10, 0, FALSE);
    drag(scr, "close, at 60", GTYP_CLOSE, 60, 84, 10, 0, FALSE);
    P_SECTION("borders");
    drag(scr, "drag, at 60", GTYP_WDRAGGING, 60, 20, 10, 0, TRUE);
    drag(scr, "bool, at 60", GTYP_BOOLGADGET, 60, 20, 10, 0, TRUE);
    drag(scr, "close, at 60", GTYP_CLOSE, 60, 20, 10, 0, TRUE);
    CloseScreen(scr);
    CloseLibrary(IntuitionBase);
    return 0;
}
