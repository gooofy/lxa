/*
 * Probe (Task S20): the address in A0 after OpenDevice().  GFA-BASIC opens
 * console.device for its output window and takes A0 as that window afterwards.
 * A device of our own shows whether A0 is what the device's Open leaves there.
 */
#include <exec/types.h>
#include <exec/devices.h>
#include <exec/errors.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <intuition/intuition.h>
#include <clib/alib_protos.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>
#include <inline/exec.h>
#include <inline/intuition.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct IntuitionBase *IntuitionBase = NULL;

extern LONG open_a0(const char *name, LONG unit, struct IORequest *io, APTR *a0);
extern const APTR own_vectors[];

asm(
"        .text                                       \n"
"        .even                                       \n"
"_open_a0:                                           \n"
"        movem.l a2/a6,-(sp)                         \n"
"        move.l  12(sp),a0                           \n"
"        move.l  16(sp),d0                           \n"
"        move.l  20(sp),a1                           \n"
"        moveq   #0,d1                               \n"
"        move.l  4.w,a6                              \n"
"        jsr     -444(a6)                            \n"
"        move.l  24(sp),a2                           \n"
"        move.l  a0,(a2)                             \n"
"        movem.l (sp)+,a2/a6                         \n"
"        rts                                         \n"
"own_open:                                           \n"
"        addq.w  #1,32(a6)                           | lib_OpenCnt \n"
"        move.b  d0,31(a1)                           | io_Error: the unit \n"
"        move.l  #0x12345678,a0                      \n"
"        rts                                         \n"
"own_close:                                          \n"
"        subq.w  #1,32(a6)                           \n"
"own_null:                                           \n"
"        moveq   #0,d0                               \n"
"        rts                                         \n"
"        .even                                       \n"
"_own_vectors:                                       \n"
"        .long   own_open, own_close, own_null, own_null, own_null, own_null, -1 \n"
);

static void show(const char *label, APTR a0, const char *name, struct IORequest *io, struct Window *w)
{
    P_STR(label, w && a0 == (APTR)w ? "the window" : a0 == (APTR)io ? "the request" :
                 a0 == (APTR)name ? "the name" : a0 == (APTR)0x12345678 ? "what Open left" :
                 a0 && a0 == (APTR)io->io_Unit ? "the unit" : !a0 ? "0" : "other");
}

int main(void)
{
    static const char own[] = "s20own.device", con[] = "console.device";
    static const struct { const char *label; LONG unit; BOOL window; } cases[] = {
        { "unit 0", 0, TRUE }, { "unit 1", 1, TRUE }, { "unit 3", 3, TRUE }, { "unit -1", -1, TRUE },
        { "unit -1, no window", -1, FALSE },
    };
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOStdReq));
    struct Device *dev;
    APTR a0;
    int i;

    P_SECTION("a device of our own");
    dev = (struct Device *)MakeLibrary((APTR)own_vectors, NULL, NULL, sizeof(struct Device), 0);
    dev->dd_Library.lib_Node.ln_Type = NT_DEVICE;
    dev->dd_Library.lib_Node.ln_Name = (char *)own;
    AddDevice(dev);
    if (!open_a0(own, 0, (struct IORequest *)io, &a0)) {
        show("opened", a0, own, (struct IORequest *)io, NULL);
        CloseDevice((struct IORequest *)io);
    }
    open_a0(own, IOERR_UNITBUSY, (struct IORequest *)io, &a0);
    show("Open failed", a0, own, (struct IORequest *)io, NULL);
    Forbid();
    Remove((struct Node *)dev);
    Permit();

    P_SECTION("console.device");
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    for (i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++) {
        struct Window *w = OpenWindowTags(NULL, WA_Width, 200, WA_Height, 80, WA_SmartRefresh, TRUE, TAG_DONE);

        io->io_Data = cases[i].window ? w : NULL;
        io->io_Length = sizeof(struct Window);
        if (open_a0(con, cases[i].unit, (struct IORequest *)io, &a0))
            P_STR(cases[i].label, "not opened");
        else {
            show(cases[i].label, a0, con, (struct IORequest *)io, w);
            CloseDevice((struct IORequest *)io);
        }
        CloseWindow(w);
    }
    CloseLibrary((struct Library *)IntuitionBase);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return 0;
}
