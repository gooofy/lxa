/*
 * Probe (Phase 281): the spelling of the names OpenDevice() and
 * OpenResource() look for.  AmigaOS 3.1 loads devices like libraries (from
 * DEVS:): another spelling is not opened, a path is, by its file part.
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/errors.h>
#include <devices/timer.h>
#include <clib/exec_protos.h>
#include <inline/exec.h>
#include "probe.h"

extern struct ExecBase *SysBase;

static UBYTE g_io[256] __attribute__((aligned(4)));

static void device(const char *name)
{
    struct IORequest *io = (struct IORequest *)g_io;
    LONG err;
    int i;

    for (i = 0; i < (int)sizeof(g_io); i++)
        g_io[i] = 0;
    io->io_Message.mn_Length = sizeof(g_io);
    err = OpenDevice((STRPTR)name, 0, io, 0);
    probe_s("OpenDevice ");
    P_LONG(name, err);
    if (!err)
        CloseDevice(io);
}

int main(void)
{
    static const char *const devs[] = {
        "clipboard.device", "Clipboard.device", "CLIPBOARD.DEVICE", "clipboard",
        "DEVS:clipboard.device", "DEVS:Clipboard.device", "RAM:none/clipboard.device",
        "timer.device", "Timer.device", "DEVS:timer.device", "RAM:none/timer.device", "timer",
    };
    static const char *const res[] = {
        "ciaa.resource", "CIAA.resource", "RAM:none/ciaa.resource", "ciaa",
    };
    int i;

    for (i = 0; i < (int)(sizeof(devs) / sizeof(devs[0])); i++)
        device(devs[i]);
    for (i = 0; i < (int)(sizeof(res) / sizeof(res[0])); i++) {
        probe_s("OpenResource ");
        P_NULL(res[i], OpenResource((STRPTR)res[i]));
    }
    return 0;
}
