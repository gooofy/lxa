/*
 * AskKeymap: asks console.device for its keymap, and the keymap what some keys write.
 *
 * Returns 10 if a key writes something else than with the keymap "usa1", which both systems
 * have without settings.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/console.h>
#include <devices/conunit.h>
#include <devices/inputevent.h>
#include <devices/keymap.h>

#include <clib/exec_protos.h>
#include <clib/keymap_protos.h>

#include "../check.h"

struct Library *KeymapBase;

/* "^" stands for the control code $9b */
static const struct { const char *what; UWORD code, qualifier; const char *text; } g_keys[] =
{
    { "the key A",        0x20, 0,                                      "a" },
    { "with shift",       0x20, IEQUALIFIER_LSHIFT,                     "A" },
    { "with caps lock",   0x20, IEQUALIFIER_CAPSLOCK,                   "A" },
    { "the key 7",        0x07, 0,                                      "7" },
    { "with shift",       0x07, IEQUALIFIER_RSHIFT,                     "&" },
    { "with caps lock",   0x07, IEQUALIFIER_CAPSLOCK,                   "7" },
    { "space",            0x40, 0,                                      " " },
    { "F2",               0x51, 0,                                      "^1~" },
    { "cursor up",        0x4c, 0,                                      "^A" },
    { "key that goes up", 0x20 | IECODE_UP_PREFIX, 0,                   "" },
};

static void try_keys(struct KeyMap *map)
{
    int i;

    for (i = 0; i < (int)(sizeof(g_keys) / sizeof(g_keys[0])); i++)
    {
        struct InputEvent event = { .ie_Class = IECLASS_RAWKEY };
        char text[16];
        LONG n;

        event.ie_Code = g_keys[i].code;
        event.ie_Qualifier = g_keys[i].qualifier;
        n = MapRawKey(&event, (STRPTR)text, sizeof(text) - 1, map);
        text[n < 0 ? 0 : n] = 0;
        if (text[0] == '\x9b')
            text[0] = '^';
        check_text(g_keys[i].what, text, g_keys[i].text);
    }
}

/* asks a console without a window */
static void ask(struct IOStdReq *io)
{
    struct KeyMap map = { 0 };

    io->io_Command = CD_ASKKEYMAP;
    io->io_Data = (APTR)&map;
    io->io_Length = sizeof(map);
    check("CD_ASKKEYMAP", DoIO((struct IORequest *)io), 0);
    check_true("all eight tables", map.km_LoKeyMapTypes && map.km_LoKeyMap && map.km_LoCapsable &&
               map.km_LoRepeatable && map.km_HiKeyMapTypes && map.km_HiKeyMap && map.km_HiCapsable &&
               map.km_HiRepeatable);
    if (map.km_LoKeyMap && map.km_HiKeyMap)
        try_keys(&map);
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));

    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 37);
    if (KeymapBase && io && !OpenDevice((STRPTR)"console.device", CONU_LIBRARY, (struct IORequest *)io, 0))
    {
        ask(io);
        CloseDevice((struct IORequest *)io);
    }
    else
        g_rc = 20;
    if (KeymapBase)
        CloseLibrary(KeymapBase);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return g_rc;
}
