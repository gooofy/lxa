/*
 * Probe (Task S12e): what MapRawKey() and RawKeyConvert() make of the raw key
 * codes at the end of the keymap's tables, which end with 0x77.  dme asks for
 * all 128 codes to learn which one is which key.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/inputevent.h>
#include <devices/keymap.h>
#include <clib/exec_protos.h>
#include <clib/keymap_protos.h>
#include <clib/console_protos.h>
#include <inline/exec.h>
#include <inline/keymap.h>
#include <inline/console.h>
#include "probe.h"

extern struct ExecBase *SysBase;
struct Library *KeymapBase;
struct Device *ConsoleDevice;

static struct InputEvent ev;

static void show(const char *name, LONG length, const UBYTE *buffer)
{
    LONG i;

    probe_s(name);
    probe_dec(length);
    for (i = 0; i < length && i < 8; i++) {
        probe_ch(' ');
        probe_hex(buffer[i], 2);
    }
}

int main(void)
{
    struct IOStdReq io;
    UBYTE buffer[16];
    static const UWORD qualifier[] = { 0, IEQUALIFIER_LSHIFT, IEQUALIFIER_LALT, IEQUALIFIER_CONTROL };
    int code, q, i;

    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 37);
    if (!KeymapBase || OpenDevice((STRPTR)"console.device", -1, (struct IORequest *)&io, 0))
        return 20;
    ConsoleDevice = io.io_Device;
    for (q = 0; q < 4; q++)
        for (code = 0x66; code <= 0xff; code++) {
            if (code == 0x80)
                code = 0xe0;
            for (i = 0; i < (int)sizeof(buffer); i++)
                buffer[i] = 0;
            ev.ie_Class = IECLASS_RAWKEY;
            ev.ie_Code = code;
            ev.ie_Qualifier = qualifier[q];
            ev.ie_EventAddress = NULL;
            probe_hex(qualifier[q], 2);
            probe_ch(' ');
            probe_hex(code, 2);
            show(": ", MapRawKey(&ev, buffer, sizeof(buffer), NULL), buffer);
            show(" | ", RawKeyConvert(&ev, buffer, sizeof(buffer), NULL), buffer);
            probe_ch('\n');
        }
    CloseLibrary(KeymapBase);
    return 0;
}
