/*
 * InputEvents: prints the keys and mouse events that its window gets.
 *
 * With WA_RMBTrap the menu button is a button like the other one.
 *
 * (C) 2027 by G. Bartsch. Licensed under the MIT License.
 */
#include <exec/types.h>
#include <devices/conunit.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>

#include <clib/console_protos.h>
#include <clib/exec_protos.h>
#include <clib/intuition_protos.h>

#include <stdio.h>

struct Library *IntuitionBase;
struct Device *ConsoleDevice;

/* what the key writes, by the keymap in use; a dead key before it counts */
static void print_characters(const struct IntuiMessage *msg)
{
    struct InputEvent key = { 0 };
    char text[16];
    LONG i, n;

    key.ie_Class = IECLASS_RAWKEY;
    key.ie_Code = msg->Code;
    key.ie_Qualifier = msg->Qualifier;
    key.ie_EventAddress = *(APTR *)msg->IAddress;
    n = RawKeyConvert(&key, (STRPTR)text, sizeof(text), NULL);
    for (i = 0; i < n; i++)
        printf(" '%c' = %d", text[i] >= ' ' && text[i] <= '~' ? text[i] : '.', (UBYTE)text[i]);
}

static void print_event(const struct IntuiMessage *msg)
{
    const char *shift = msg->Qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT) ? "shift + " : "";
    UWORD code = msg->Code & ~IECODE_UP_PREFIX;
    const char *way = msg->Code & IECODE_UP_PREFIX ? "up" : "down";

    switch (msg->Class)
    {
        case IDCMP_MOUSEMOVE:
            printf("pointer at %d,%d\n", msg->MouseX, msg->MouseY);
            break;
        case IDCMP_MOUSEBUTTONS:
            printf("%s%s button %s\n", shift, code == IECODE_LBUTTON ? "left" : code == IECODE_RBUTTON ? "right" : "middle", way);
            break;
        case IDCMP_RAWKEY:
            printf("%skey $%02x %s", shift, code, way);
            if (!(msg->Code & IECODE_UP_PREFIX))
                print_characters(msg);
            printf("\n");
            break;
    }
}

static void watch(struct Window *win)
{
    struct IntuiMessage *msg;
    BOOL open = TRUE;

    while (open)
    {
        WaitPort(win->UserPort);
        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort)))
        {
            print_event(msg);
            if (msg->Class == IDCMP_CLOSEWINDOW)
                open = FALSE;
            ReplyMsg((struct Message *)msg);
        }
    }
}

int main(void)
{
    struct IOStdReq console = { 0 };    /* only for its io_Device */
    struct Window *win = NULL;

    IntuitionBase = OpenLibrary((STRPTR)"intuition.library", 37);
    if (IntuitionBase && !OpenDevice((STRPTR)"console.device", CONU_LIBRARY, (struct IORequest *)&console, 0))
    {
        ConsoleDevice = console.io_Device;
        win = OpenWindowTags(NULL,
                             WA_Left, 60, WA_Top, 30, WA_Width, 240, WA_Height, 70,
                             WA_Title, (ULONG)"Keys and Mouse",
                             WA_Activate, TRUE, WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE,
                             WA_RMBTrap, TRUE, WA_ReportMouse, TRUE,
                             WA_IDCMP, IDCMP_MOUSEMOVE | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY | IDCMP_CLOSEWINDOW,
                             TAG_END);
        if (win)
        {
            watch(win);
            CloseWindow(win);
            printf("window closed by its gadget\n");
        }
        CloseDevice((struct IORequest *)&console);
    }
    if (IntuitionBase)
        CloseLibrary(IntuitionBase);
    return win ? 0 : 20;
}
